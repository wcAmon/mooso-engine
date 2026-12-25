// 物件配方（"type": "model"）：agent 用一份 JSON 把任何場景物件「組」出來。
// 一個物件是好幾個零件；每個零件先選一個基本形狀，再照順序套修改器（倒角、細分、噪聲位移、彎曲、陣列、表面散佈…），
// 最後整個物件烘一次遮蔽。做法和 Blender 的修改器堆疊／幾何節點相同，只是全部在引擎裡用 C++ 算，不需要 Blender。
#include "props.h"

#include <algorithm>
#include <unordered_map>

#include "../core/noise.h"
#include "poly.h"

namespace mo {

namespace {
struct Ctx { std::string* err; int depth; };
bool fail(Ctx& cx, const std::string& msg) { if (cx.err && cx.err->empty()) *cx.err = msg; return false; }

Vec3 vec3of(const Json& j, Vec3 d) { return j.isNum() ? Vec3(j.f()) : j.vec3(d); }
int axisOf(const Json& j, int d) { const std::string& s = j.str(); return s == "x" ? 0 : s == "y" ? 1 : s == "z" ? 2 : d; }
Mat4 partMatrix(const Json& p) {
    Vec3 r = p.vec3("rot", Vec3(0)) * DEG;
    Vec3 s = vec3of(p["scale"], Vec3(1));
    return mtranslate(p.vec3("at", Vec3(0))) * mrot(qy(r.y) * qx(r.x) * qz(r.z)) * mscale(s);
}
PMat matOf(const Json& p, const PMat* base) {
    PMat m;
    if (base) m = *base;
    m.c = p.color("color", m.c);
    if (p.has("material")) { int k = kindByName(p.str("material", "").c_str()); if (k >= 0) m.kind = (u8)k; }
    if (p.has("rough")) m.rough = (u8)(msat(p.f("rough", 0.6f)) * 255);
    if (p.has("metal")) m.metal = (u8)(msat(p.f("metal", 0)) * 255);
    if (p.has("glow")) { m.kind = K_GLOW; m.rough = 255; m.metal = 0; m.param = (u8)(msat(p.f("glow", 3) / 16) * 255); }
    if (p.has("wind")) m.param = (u8)(msat(p.f("wind", 0)) * 255);
    if (p.has("hard")) m.hard = p.f("hard", 180);
    if (p.has("twoSided")) m.twoSided = p.boolean("twoSided", false);
    return m;
}
Aabb boundsOf(const PolyMesh& pm) { Aabb b; for (auto& x : pm.v) b.add(x.p); return b; }
f32 det3m(const Mat4& m) {
    Vec3 a(m.m[0], m.m[1], m.m[2]), b(m.m[4], m.m[5], m.m[6]), c(m.m[8], m.m[9], m.m[10]);
    return dot(a, cross(b, c));
}
void tintMesh(Mesh& m, size_t v0, f32 t) {
    for (size_t k = v0; k < m.v.size(); k++) { Rgb8& c = m.v[k].c; c = {(u8)mclamp(c.r * t, 0.0f, 255.0f), (u8)mclamp(c.g * t, 0.0f, 255.0f), (u8)mclamp(c.b * t, 0.0f, 255.0f)}; }
}
void mergePoly(PolyMesh& dst, const PolyMesh& c) {       // 兩邊的材質表相同
    u32 v0 = (u32)dst.v.size(), f0 = (u32)dst.f.size();
    dst.v.insert(dst.v.end(), c.v.begin(), c.v.end());
    for (PFace q : c.f) { for (int k = 0; k < q.n; k++) q.v[k] += v0; q.root += f0; dst.f.push_back(q); }
}

// array／mirror 之後，每一份要放在哪裡（第一份是原本那一份）。
// 這兩個修改器在「整個物件」的座標裡做：零件先照 at／rot／scale 擺好再複製，
// 所以 {"at": [1.2, 0, 0.7], "mods": [{"mirror": "x"}, {"mirror": "z"}]} 就是四個角各一根柱子。
bool copyMatrices(const std::string& op, const Json& md, const Aabb& bounds, std::vector<Mat4>& Ms, std::vector<f32>& tints, Ctx& cx) {
    const Json& val = md.a[0];
    Vec3 ctr = md.vec3("center", Vec3(0));
    if (op == "mirror") {
        int ax = axisOf(val, -1);
        if (ax < 0) return fail(cx, "mirror 要寫軸：{\"mirror\": \"x\"}（x、y 或 z；對著整個物件的原點，或用 center 指定）");
        Vec3 sc(1);
        sc[ax] = -1;
        Ms.push_back(Mat4());
        Ms.push_back(mtranslate(ctr) * mscale(sc) * mtranslate(-ctr));
        tints.assign(2, 1.0f);
        return true;
    }
    if (!val.isNum()) return fail(cx, "array 要寫個數：{\"array\": 8, \"offset\": [0.3, 0, 0]} 或 {\"array\": 12, \"around\": \"y\"}");
    int n = mclamp(val.i(2), 1, 512);
    u32 seed = (u32)md.i("seed", 1);
    if (md.has("around")) {
        int ax = axisOf(md["around"], -1);
        if (ax < 0) return fail(cx, "array 的 around 要寫軸：\"x\"、\"y\" 或 \"z\"");
        f32 deg = md.f("angle", 360), start = md.f("start", 0) * DEG;
        int div = mabs(deg) >= 359.9f ? n : mmax(n - 1, 1);
        Mat4 T = mtranslate(ctr), Ti = mtranslate(-ctr);
        for (int i = 0; i < n; i++) Ms.push_back(T * mrot(qaxis(Vec3(ax == 0, ax == 1, ax == 2), start + deg * DEG * i / div)) * Ti);
    } else {
        Vec3 off = md.vec3("offset", Vec3(1, 0, 0));
        for (int i = 0; i < n; i++) Ms.push_back(mtranslate(off * (f32)i));
    }
    // 每一份稍微不一樣：位置（jitter，公尺）、角度（turn，度；繞著自己的中心）、深淺（vary）
    Vec3 jit = vec3of(md["jitter"], Vec3(0)), turn = vec3of(md["turn"], Vec3(0)) * DEG;
    f32 vary = md.f("vary", 0);
    Rng r(seed, 5);
    Vec3 c0 = bounds.valid() ? bounds.center() : Vec3(0);
    for (int i = 0; i < n; i++) {
        tints.push_back(vary > 0 ? 1 + r.range(-vary, vary) : 1.0f);
        if (len2(jit) + len2(turn) <= 0) continue;
        Vec3 c = Ms[i].pt(c0);
        Vec3 d(r.range(-jit.x, jit.x), r.range(-jit.y, jit.y), r.range(-jit.z, jit.z));
        Quat q = qy(r.range(-turn.y, turn.y)) * qx(r.range(-turn.x, turn.x)) * qz(r.range(-turn.z, turn.z));
        Ms[i] = mtranslate(c + d) * mrot(q) * mtranslate(-c) * Ms[i];
    }
    return true;
}

// 表面上的點：間距至少 spacing（Poisson-disk，丟飛鏢法）。只取法線的 y ≥ minUp 的面
void surfacePoints(const PolyMesh& pm, f32 spacing, u32 seed, f32 minUp, int maxN, std::vector<Vec3>& P, std::vector<Vec3>& N) {
    struct T { Vec3 a, b, c, n; };
    std::vector<T> tris;
    std::vector<f32> acc;
    f32 total = 0;
    auto add = [&](Vec3 a, Vec3 b, Vec3 c) {
        Vec3 n = cross(b - a, c - a);
        f32 ar = len(n) * 0.5f;
        if (ar < 1e-12f) return;
        n = n * (0.5f / ar);
        if (n.y < minUp) return;
        total += ar;
        tris.push_back({a, b, c, n});
        acc.push_back(total);
    };
    for (auto& q : pm.f) {
        add(pm.v[q.v[0]].p, pm.v[q.v[1]].p, pm.v[q.v[2]].p);
        if (q.n == 4) add(pm.v[q.v[0]].p, pm.v[q.v[2]].p, pm.v[q.v[3]].p);
    }
    if (tris.empty() || spacing <= 0) return;
    Rng r(seed, 77);
    int tries = (int)mmin((f32)maxN * 12.0f, total / (spacing * spacing) * 14.0f + 8);
    std::unordered_map<u64, std::vector<u32>> grid;
    f32 inv = 1 / spacing;
    auto key = [&](Vec3 p, int dx, int dy, int dz) {
        i64 x = (i64)mfloor(p.x * inv) + dx, y = (i64)mfloor(p.y * inv) + dy, z = (i64)mfloor(p.z * inv) + dz;
        return ((u64)(x & 0x1fffff) << 42) | ((u64)(y & 0x1fffff) << 21) | (u64)(z & 0x1fffff);
    };
    for (int i = 0; i < tries && (int)P.size() < maxN; i++) {
        f32 pick = r.f() * total;
        size_t ti = (size_t)(std::lower_bound(acc.begin(), acc.end(), pick) - acc.begin());
        if (ti >= tris.size()) ti = tris.size() - 1;
        f32 u = r.f(), v = r.f();
        if (u + v > 1) { u = 1 - u; v = 1 - v; }
        Vec3 p = tris[ti].a + (tris[ti].b - tris[ti].a) * u + (tris[ti].c - tris[ti].a) * v;
        bool ok = true;
        for (int dz = -1; dz <= 1 && ok; dz++) for (int dy = -1; dy <= 1 && ok; dy++) for (int dx = -1; dx <= 1 && ok; dx++) {
            auto it = grid.find(key(p, dx, dy, dz));
            if (it == grid.end()) continue;
            for (u32 k : it->second) if (len2(P[k] - p) < spacing * spacing) { ok = false; break; }
        }
        if (!ok) continue;
        grid[key(p, 0, 0, 0)].push_back((u32)P.size());
        P.push_back(p);
        N.push_back(tris[ti].n);
    }
}

bool buildPart(const Json& p, Mesh& out, Ctx& cx, const PMat* inherit, const Mat4& parent);

bool buildShape(const Json& p, PolyMesh& pm, u16 m, Ctx& cx) {
    std::string sh = p.str("shape", "box");
    if (sh == "box") {
        Vec3 s = vec3of(p["size"], Vec3(1));
        Vec3 sg = vec3of(p["segments"], Vec3(1));
        pm.box({-s.x * 0.5f, 0, -s.z * 0.5f}, {s.x * 0.5f, s.y, s.z * 0.5f}, m, (int)sg.x, (int)sg.y, (int)sg.z);
    } else if (sh == "sphere") {
        Vec3 r = vec3of(p["radius"], Vec3(0.5f));
        pm.sphere({0, r.y, 0}, r, mclamp(p.i("segments", 4), 1, 24), m);
    } else if (sh == "cylinder" || sh == "cone") {
        f32 r = p.f("radius", 0.5f), r2 = p.f("radius2", sh == "cone" ? 0 : r), h = p.f("height", 1);
        int seg = mclamp(p.i("segments", 1), 1, 64);
        std::vector<Vec2> pr;
        pr.push_back({0, 0});
        for (int i = 0; i <= seg; i++) { f32 t = (f32)i / seg; f32 rr = mlerp(r, r2, t); if (rr > 1e-6f) pr.push_back({rr, h * t}); }
        pr.push_back({0, h});
        pm.lathe(pr, mclamp(p.i("sides", 16), 3, 96), m);
    } else if (sh == "lathe") {
        std::vector<Vec2> pr;
        const Json& a = p["profile"];
        for (size_t i = 0; i < a.size(); i++) pr.push_back({a[i][0].f(), a[i][1].f()});
        if (pr.size() < 2) return fail(cx, "lathe 需要 profile：[[半徑, 高], …] 至少兩點");
        pm.lathe(pr, mclamp(p.i("sides", 16), 3, 96), m);
    } else if (sh == "extrude") {
        std::vector<Vec2> ol;
        const Json& a = p["outline"];
        for (size_t i = 0; i < a.size(); i++) ol.push_back({a[i][0].f(), a[i][1].f()});
        if (ol.size() < 3) return fail(cx, "extrude 需要 outline：[[x, y], …] 至少三點");
        f32 d = p.f("depth", 0.1f);
        pm.extrude(ol, -d * 0.5f, d * 0.5f, m);
    } else if (sh == "tube") {
        std::vector<Vec3> path;
        const Json& a = p["path"];
        for (size_t i = 0; i < a.size(); i++) path.push_back(a[i].vec3());
        if (path.size() < 2) return fail(cx, "tube 需要 path：[[x, y, z], …] 至少兩點");
        int sm = mclamp(p.i("smooth", 0), 0, 16);
        if (sm > 0 && path.size() > 2) {
            std::vector<Vec3> q;
            int n = sm * ((int)path.size() - 1);
            for (int i = 0; i <= n; i++) q.push_back(spline(path, (f32)i / n));
            path.swap(q);
        }
        std::vector<f32> rs;
        const Json& rj = p["radius"];
        if (rj.isArr()) for (size_t i = 0; i < rj.size(); i++) rs.push_back(rj[i].f());
        else rs.push_back(rj.f(0.05f));
        auto rad = [&](f32 t) {
            if (rs.size() == 1) return rs[0];
            f32 x = t * (rs.size() - 1);
            size_t i = (size_t)mmin(x, (f32)rs.size() - 2);
            return mlerp(rs[i], rs[i + 1], x - i);
        };
        bool caps = p.boolean("caps", true);
        pm.sweep(path, rad, mclamp(p.i("sides", 8), 3, 48), m, caps, caps, p.f("squash", 1));
    } else if (sh == "plane") {
        Vec3 s = vec3of(p["size"], Vec3(1));
        Vec3 sg = vec3of(p["segments"], Vec3(1));
        f32 w = s.x, d = p["size"].isArr() && p["size"].size() == 2 ? p["size"][1].f() : s.z;
        int nx = (int)sg.x, nz = p["segments"].isArr() && p["segments"].size() == 2 ? p["segments"][1].i(1) : (int)sg.z;
        pm.grid({-w * 0.5f, 0, -d * 0.5f}, {w, 0, 0}, {0, 0, d}, nx, nz, m);
        pm.mats[m].twoSided = p.boolean("twoSided", true);
    } else return fail(cx, "沒有「" + sh + "」這種形狀。可用的：box, sphere, cylinder, cone, lathe, extrude, tube, plane, blob, prop");
    return true;
}

// P：零件自己的 at／rot／scale。形狀類的修改器（bevel、noise、taper…）在零件自己的座標裡做；
// 一遇到 array／mirror 就先把零件擺到位置上，之後的修改器都在整個物件的座標裡做。placed 回報擺了沒
bool applyMods(const Json& mods, PolyMesh& pm, Mesh& extra, Ctx& cx, const Mat4& P, bool& placed) {
    auto place = [&]() {
        if (placed) return;
        placed = true;
        pm.transform(P);
        if (det3m(P) < 0) pm.flip();
        if (!extra.v.empty()) { Mesh e1; e1.v.swap(extra.v); e1.idx.swap(extra.idx); extra.append(e1, &P); }
    };
    for (size_t mi = 0; mi < mods.size(); mi++) {
        const Json& md = mods[mi];
        if (!md.isObj() || md.k.empty()) return fail(cx, "mods 的每一項要是物件，例如 {\"bevel\": 0.02}");
        const std::string& op = md.k[0];
        const Json& val = md.a[0];
        u32 seed = (u32)md.i("seed", 1);
        if (op == "bevel") {
            pm.bevel(val.f(0.02f), md.f("angle", 30));
            pm.normalWeight = 2;
            for (auto& m : pm.mats) m.hard = 180;
        } else if (op == "subdivide") pm.subdivide(mclamp(val.i(1), 0, 4));
        else if (op == "crease") pm.creaseByAngle(val.f(30), md.f("sharp", 9));
        else if (op == "smooth") pm.smooth(mclamp(val.i(1), 0, 50), md.f("amount", 0.5f));
        else if (op == "solidify") pm.solidify(val.f(0.02f));
        else if (op == "hard") { for (auto& m : pm.mats) m.hard = val.f(180); }
        else if (op == "noise") {
            f32 amt = val.f(0.05f), sc = md.f("scale", 2);
            int oct = mclamp(md.i("octaves", 4), 1, 8);
            std::string kind = md.str("kind", "fbm");
            bool hasAxis = md.has("along");
            Vec3 along = md.vec3("along", Vec3(0, 1, 0));
            auto fn = [&](Vec3 p) {
                if (kind == "ridged") return ridged3(p * sc, oct, seed) * 2 - 1;
                if (kind == "cells") { Cell c = worley3(p * sc, seed); return mmin(c.f2 - c.f1, 1.0f) * 2 - 1; }
                return fbm3(p * sc, oct, seed);
            };
            if (hasAxis) pm.deform([&](Vec3 p) { return p + along * (fn(p) * amt); });
            else pm.displace([&](const PVert& x, Vec3) { return fn(x.p) * amt; });
        } else if (op == "taper" || op == "twist" || op == "bend") {
            int ax = axisOf(md["axis"], 1), u = (ax + 1) % 3, w = (ax + 2) % 3;
            Aabb b = boundsOf(pm);
            f32 lo = b.lo[ax], L = mmax(b.hi[ax] - lo, 1e-6f);
            Vec3 c = (b.lo + b.hi) * 0.5f;
            f32 k = val.f(op == "taper" ? 0.5f : 45);
            if (op == "taper") pm.deform([&](Vec3 p) { f32 s = mlerp(1.0f, k, (p[ax] - lo) / L); p[u] = c[u] + (p[u] - c[u]) * s; p[w] = c[w] + (p[w] - c[w]) * s; return p; });
            else if (op == "twist") pm.deform([&](Vec3 p) {
                f32 a = k * DEG * (p[ax] - lo) / L, cs = mcos(a), sn = msin(a), x = p[u] - c[u], y = p[w] - c[w];
                p[u] = c[u] + x * cs - y * sn; p[w] = c[w] + x * sn + y * cs;
                return p;
            });
            else {
                int to = axisOf(md["toward"], u);
                if (to == ax) to = u;
                f32 th = k * DEG;
                if (mabs(th) > 1e-4f) {
                    f32 R = L / th;
                    pm.deform([&](Vec3 p) { f32 a = (p[ax] - lo) / R, rho = R - (p[to] - c[to]); p[to] = c[to] + R - rho * mcos(a); p[ax] = lo + rho * msin(a); return p; });
                }
            }
        } else if (op == "wear" || op == "dirt" || op == "weather") {
            pm.weather(md.f("wear", op == "weather" ? val.f(0.5f) : 0), md.f("dirt", op == "weather" ? val.f(0.5f) : 0), md.f("scale", 0), seed);
        } else if (op == "tint") {
            f32 amt = val.f(0.2f), sc = md.f("scale", 3), bot = md.f("bottom", 1), top = md.f("top", 1);
            Aabb b = boundsOf(pm);
            f32 H = mmax(b.hi.y - b.lo.y, 1e-6f);
            for (auto& x : pm.v) x.tint *= mclamp((1 + amt * fbm3(x.p * sc, 3, seed)) * mlerp(bot, top, (x.p.y - b.lo.y) / H), 0.2f, 2.0f);
        } else if (op == "array" || op == "mirror") {
            place();
            std::vector<Mat4> Ms;
            std::vector<f32> tints;
            if (!copyMatrices(op, md, boundsOf(pm), Ms, tints, cx)) return false;
            PolyMesh one = pm;
            pm.v.clear(); pm.f.clear();
            Mesh e1;
            e1.v.swap(extra.v); e1.idx.swap(extra.idx);
            for (size_t i = 0; i < Ms.size(); i++) {
                PolyMesh c = one;
                c.transform(Ms[i]);
                if (det3m(Ms[i]) < 0) c.flip();
                if (tints[i] != 1) for (auto& x : c.v) x.tint *= tints[i];
                mergePoly(pm, c);
                if (!e1.v.empty()) { size_t v0 = extra.v.size(); extra.append(e1, &Ms[i]); if (tints[i] != 1) tintMesh(extra, v0, tints[i]); }
            }
        } else if (op == "scatter") {
            if (!val.isObj()) return fail(cx, "scatter 的值要是一個零件，例如 {\"scatter\": {\"shape\": \"sphere\", \"radius\": 0.02}, \"spacing\": 0.2}");
            f32 spacing = md.f("spacing", 0.25f);
            std::vector<Vec3> P, N;
            surfacePoints(pm, spacing, seed, md.f("up", -2), mclamp(md.i("max", 600), 1, 5000), P, N);
            Mesh inst;
            Ctx sub{cx.err, cx.depth + 1};
            if (!buildPart(val, inst, sub, &pm.mats[0], Mat4())) return false;
            bool alignUp = md.str("align", "normal") == "up";
            f32 s0 = 1, s1 = 1;
            if (md["scale"].isArr()) { s0 = md["scale"][0].f(1); s1 = md["scale"][1].f(1); } else s0 = s1 = md.f("scale", 1);
            f32 sink = md.f("sink", 0), vary = md.f("vary", 0);
            Rng r(seed, 9);
            for (size_t i = 0; i < P.size(); i++) {
                Quat q = alignUp ? Quat{0, 0, 0, 1} : qbetween(Vec3(0, 1, 0), N[i]);
                q = q * qy(r.f() * TAU);
                f32 s = r.range(s0, s1);
                Mat4 M = mtrs(P[i] - N[i] * (sink * s), q, Vec3(s));
                size_t v0 = extra.v.size();
                extra.append(inst, &M);
                if (vary > 0) tintMesh(extra, v0, 1 + r.range(-vary, vary));
            }
        } else return fail(cx, "沒有「" + op + "」這種修改器。可用的：bevel, subdivide, crease, smooth, solidify, hard, noise, taper, twist, bend, weather, tint, array, mirror, scatter");
    }
    return true;
}

// 距離場零件：好幾個球、膠囊、方塊融合（或挖掉）成一個有機的形狀
bool buildBlob(const Json& p, Mesh& out, Ctx& cx, const PMat& pmat, const Mat4& M) {
    struct It { int kind; bool cut; Vec3 a, b; f32 r0, r1; };
    std::vector<It> items;
    const Json& arr = p["items"];
    Aabb bb;
    for (size_t i = 0; i < arr.size(); i++) {
        const Json* it = &arr[i];
        bool cut = false;
        if (it->has("cut")) { it = &(*it)["cut"]; cut = true; }
        It x; x.cut = cut; x.kind = -1; x.r0 = x.r1 = 0;
        const Json& b = (*it)["ball"], &c = (*it)["capsule"], &bx = (*it)["box"];
        if (b.isArr() && b.size() >= 4) { x.kind = 0; x.a = b.vec3(); x.r0 = b[3].f(); x.b = b.size() >= 6 ? Vec3(b[3].f(), b[4].f(), b[5].f()) : Vec3(x.r0); }
        else if (c.isArr() && c.size() >= 7) { x.kind = 1; x.a = Vec3(c[0].f(), c[1].f(), c[2].f()); x.b = Vec3(c[3].f(), c[4].f(), c[5].f()); x.r0 = c[6].f(); x.r1 = c.size() > 7 ? c[7].f() : x.r0; }
        else if (bx.isArr() && bx.size() >= 6) { x.kind = 2; x.a = Vec3(bx[0].f(), bx[1].f(), bx[2].f()); x.b = Vec3(bx[3].f(), bx[4].f(), bx[5].f()); x.r0 = bx.size() > 6 ? bx[6].f() : 0.03f; }
        if (x.kind < 0) return fail(cx, "blob 的 items 每一項要是 {\"ball\": [x,y,z,r]}（或 [x,y,z,rx,ry,rz]）、{\"capsule\": [x0,y0,z0,x1,y1,z1,r0,r1]}、{\"box\": [cx,cy,cz,半寬,半高,半深,圓角]}，外面包一層 {\"cut\": …} 表示挖掉");
        if (!cut) {
            if (x.kind == 0) { bb.add(x.a - x.b); bb.add(x.a + x.b); }
            else if (x.kind == 1) { f32 r = mmax(x.r0, x.r1); bb.add(x.a - Vec3(r)); bb.add(x.a + Vec3(r)); bb.add(x.b - Vec3(r)); bb.add(x.b + Vec3(r)); }
            else { bb.add(x.a - x.b); bb.add(x.a + x.b); }
        }
        items.push_back(x);
    }
    if (items.empty() || !bb.valid()) return fail(cx, "blob 需要 items（至少一個不是 cut 的）");
    f32 blend = p.f("blend", 0.08f);
    const Json& nz = p["noise"];
    f32 namt = nz.isObj() ? nz.f("amount", 0.05f) : nz.f(0), nsc = nz.isObj() ? nz.f("scale", 2) : 2;
    int noct = nz.isObj() ? mclamp(nz.i("octaves", 4), 1, 8) : 4;
    bool ridged = nz.isObj() && nz.str("kind", "fbm") == "ridged";
    u32 seed = (u32)p.i("seed", 1);
    Vec3 ext = bb.hi - bb.lo;
    f32 big = mmax(ext.x, mmax(ext.y, ext.z));
    f32 step = mclamp(p.f("step", big / 28), big / 90, big / 6);
    f32 pad = mabs(namt) + step * 2 + blend * 0.3f;
    auto f = [&](Vec3 q) {
        f32 d = 1e9f;
        for (auto& x : items) {
            f32 v = x.kind == 0 ? sd::ell(q, x.a, x.b) : x.kind == 1 ? sd::cap(q, x.a, x.b, x.r0, x.r1) : sd::box(q, x.a, x.b, x.r0);
            d = x.cut ? sd::sub(d, v, blend) : (d > 1e8f ? v : sd::uni(d, v, blend));
        }
        if (namt != 0) d -= namt * (ridged ? ridged3(q * nsc, noct, seed) * 2 - 1 : fbm3(q * nsc, noct, seed));
        return p.boolean("floor", false) ? mmax(d, -q.y) : d;
    };
    Mesher m;
    m.m = M;
    m.c = pmat.c; m.kind = pmat.kind; m.rough = pmat.rough; m.metal = pmat.metal; m.param = pmat.param;
    MeshSdfOpt o;
    Rgb8 top = p.color("top", pmat.c);
    bool hasTop = p.has("top");
    f32 tintAmt = p.f("tint", 0.18f);
    o.color = [&](Vec3 q, Vec3 n) {
        f32 t = 1 + tintAmt * fbm3(q * (nsc * 1.7f), 3, seed + 9);
        Rgb8 c = pmat.c;
        if (hasTop) c = mixrgb(c, top, msmooth(0.45f, 0.8f, n.y + 0.25f * fbm3(q * nsc * 2, 2, seed + 4)));
        return Rgb8{(u8)mclamp(c.r * t, 0.0f, 255.0f), (u8)mclamp(c.g * t, 0.0f, 255.0f), (u8)mclamp(c.b * t, 0.0f, 255.0f)};
    };
    m.sdf(f, bb.lo - Vec3(pad), bb.hi + Vec3(pad), step, o);
    out.append(m.out);
    return true;
}

bool buildPart(const Json& p, Mesh& out, Ctx& cx, const PMat* inherit, const Mat4& parent) {
    if (!p.isObj()) return fail(cx, "parts 的每一項要是物件：{\"shape\": …}");
    if (cx.depth > 4) return fail(cx, "零件套太多層了（scatter／prop／group 最多 4 層）");
    Mat4 P = partMatrix(p);
    PMat pmat = matOf(p, inherit);
    std::string sh = p.str("shape", p.has("prop") ? "prop" : p.has("parts") ? "group" : "box");
    if (sh == "prop" || sh == "group" || sh == "blob") {
        // 整組零件、內建道具、距離場零件：先在自己的位置組好，再做 array／mirror（其他修改器只能用在單一形狀上）
        Mesh g;
        if (sh == "prop") {
            Mesh sub;
            Json spec = p["prop"];
            if (spec.isStr()) { Json o = Json::obj(); o.set("type", spec); spec = o; }
            if (!spec.isObj()) return fail(cx, "prop 零件要寫 \"prop\": 道具規格或種類名，例如 {\"prop\": {\"type\": \"crate\", \"size\": 0.6}}");
            if (!spec.has("ao")) spec.set("ao", Json(false));        // 遮蔽等整個物件組好再一起烘
            std::string e;
            PropInfo pi;
            if (cx.depth >= 3 || !buildProp(spec, sub, &pi, &e)) return fail(cx, e.empty() ? "prop 套太多層了" : e);
            g.append(sub, &P);
            g.twoSided = sub.twoSided;
        } else if (sh == "group") {      // 一組零件共用位置、旋轉、顏色
            const Json& ps = p["parts"];
            if (!ps.isArr() || ps.size() == 0) return fail(cx, "group 需要 parts：[{\"shape\": …}, …]");
            Ctx sub{cx.err, cx.depth + 1};
            for (size_t i = 0; i < ps.size(); i++) if (!buildPart(ps[i], g, sub, &pmat, P)) return false;
        } else if (!buildBlob(p, g, cx, pmat, P)) return false;
        const Json& mods = p["mods"];
        for (size_t mi = 0; mi < mods.size(); mi++) {
            const Json& md = mods[mi];
            if (!md.isObj() || md.k.empty()) return fail(cx, "mods 的每一項要是物件，例如 {\"mirror\": \"x\"}");
            const std::string& op = md.k[0];
            if (op != "array" && op != "mirror") return fail(cx, sh + " 零件只能用 array 與 mirror 這兩個修改器（「" + op + "」要寫在裡面的單一形狀上）");
            std::vector<Mat4> Ms;
            std::vector<f32> tints;
            if (!copyMatrices(op, md, g.bounds(), Ms, tints, cx)) return false;
            Mesh one;
            one.v.swap(g.v); one.idx.swap(g.idx);
            for (size_t i = 0; i < Ms.size(); i++) { size_t v0 = g.v.size(); g.append(one, &Ms[i]); if (tints[i] != 1) tintMesh(g, v0, tints[i]); }
        }
        out.append(g, &parent);
        if (g.twoSided) out.twoSided = true;
        return true;
    }
    PolyMesh pm;
    u16 m = pm.mat(pmat);
    if (!p.has("hard")) pm.mats[m].hard = 40;
    if (!buildShape(p, pm, m, cx)) return false;
    Mesh extra;
    bool placed = false;
    if (p["mods"].isArr() && !applyMods(p["mods"], pm, extra, cx, P, placed)) return false;
    Mat4 M = placed ? parent : parent * P;
    pm.transform(M);
    if (det3m(M) < 0) pm.flip();
    pm.toMesh(out);
    if (!extra.v.empty()) out.append(extra, &M);
    return true;
}
}  // namespace

bool buildModel(const Json& spec, Mesh& out, PropInfo& info, std::string* err) {
    Ctx cx{err, 0};
    const Json& parts = spec["parts"];
    if (!parts.isArr() || parts.size() == 0) return fail(cx, "model 需要 parts：[{\"shape\": \"box\", …}, …]");
    PMat base = matOf(spec, nullptr);
    for (size_t i = 0; i < parts.size(); i++) {
        std::string e;
        Ctx c1{&e, 0};
        if (!buildPart(parts[i], out, c1, &base, Mat4())) return fail(cx, "parts[" + std::to_string(i) + "]：" + e);
    }
    // 平均顏色（照面積）給反射光用；有發光的零件就算會發光
    f64 sum[3] = {0, 0, 0}, area = 0, glow = 0;
    for (size_t i = 0; i + 2 < out.idx.size(); i += 3) {
        const Vtx& a = out.v[out.idx[i]], &b = out.v[out.idx[i + 1]], &c = out.v[out.idx[i + 2]];
        f64 ar = len(cross(b.p - a.p, c.p - a.p)) * 0.5;
        Vec3 lin = rgb2lin(a.c);
        sum[0] += lin.x * ar; sum[1] += lin.y * ar; sum[2] += lin.z * ar; area += ar;
        if (a.kind == K_GLOW) glow += ar * a.param / 255.0 * 16;
    }
    if (area > 0) {
        info.albedo = {(u8)(lin2srgb((f32)(sum[0] / area)) * 255), (u8)(lin2srgb((f32)(sum[1] / area)) * 255), (u8)(lin2srgb((f32)(sum[2] / area)) * 255)};
        info.emissive = (f32)mmin(glow / area * 4, 6.0);
    }
    info.solid = spec.boolean("solid", true);
    if (spec["box"].isArr() && spec["box"].size() == 2) info.box = {spec["box"][0].vec3(), spec["box"][1].vec3()};
    return true;
}

}  // namespace mo
