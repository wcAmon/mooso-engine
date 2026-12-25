#include "props.h"

#include <string.h>

#include "../core/noise.h"
#include "poly.h"

namespace mo {

namespace {
typedef std::vector<Vec3> Ring;
// 菱形截面的刀身：ys 是沿刀身的位置，w 是半寬（沿 Z），th 是半厚（沿 X）
void blade(Mesher& m, const std::vector<Vec3>& yWT, f32 curve = 0) {
    std::vector<Ring> rs;
    for (auto& s : yWT) {
        f32 y = s.x, w = mmax(s.y, 0.0004f), t = mmax(s.z, 0.0003f), cz = curve * y * y;
        rs.push_back({{0, y, cz - w}, {-t, y, cz}, {0, y, cz + w}, {t, y, cz}});
    }
    m.rings(rs, true, true, 30);
}
Rgb8 C(const Json& j, const char* k, u32 d) { return j.color(k, hexrgb(d)); }

void spear(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 2.5f), back = L * 0.36f, tipL = j.f("blade", 0.34f);
    m.col(C(j, "shaft", 0x5a3a22)).mat(K_WOOD, 0.6f);
    m.push().move(0, -back, 0).cyl(0.017f, L - tipL, 10, 0.004f).pop();
    m.col(C(j, "metal", 0xc9d1da)).mat(K_STEEL, 0.28f, 1);
    f32 y0 = L - back - tipL;
    m.push().move(0, y0 - 0.05f, 0).cyl(0.024f, 0.07f, 10, 0.006f, 0.019f).pop();
    blade(m, {{y0, 0.012f, 0.010f}, {y0 + tipL * 0.22f, 0.042f, 0.012f}, {y0 + tipL * 0.55f, 0.030f, 0.009f}, {y0 + tipL, 0.001f, 0.001f}});
    m.push().move(0, -back - 0.02f, 0).cone(0.022f, 0.0f, 8).ball(0.024f, 0.03f, 0.024f, 8, 6).pop();
    if (j.boolean("tassel", true)) {
        m.col(C(j, "tassel", 0xb3261e)).mat(K_SILK, 0.7f);
        m.push().move(0, y0 - 0.06f, 0).rx(PI).lathe({{0.02f, 0}, {0.05f, 0.05f}, {0.045f, 0.16f}, {0.012f, 0.2f}, {0, 0.2f}}, {10}).pop();
    }
    in.reach = L - back; in.twoHanded = true; in.offhand = 0.55f;
}
void sword(Mesher& m, const Json& j, PropInfo& in, f32 dl, f32 dw, bool two) {
    f32 L = j.f("length", dl), w = j.f("width", dw) * 0.5f, curve = j.f("curve", 0), grip = two ? 0.30f : 0.13f;
    std::string guard = j.str("guard", "cross");
    m.col(C(j, "metal", 0xcfd6de)).mat(K_STEEL, j.f("rough", 0.25f), 1);
    blade(m, {{0.045f, w * 0.85f, 0.006f}, {L * 0.3f, w, 0.0055f}, {L * 0.78f, w * 0.9f, 0.0045f}, {L * 0.93f, w * 0.55f, 0.003f}, {L, 0.001f, 0.001f}}, curve);
    m.col(C(j, "guard", 0xc8a24a)).mat(K_GOLD, 0.35f, 1);
    if (guard == "cross") m.push().move(0, 0.035f, 0).box(0.03f, 0.022f, w * 2 + (two ? 0.16f : 0.11f), 0.008f).pop();
    else if (guard == "round") m.push().move(0, 0.028f, 0).cyl(w + 0.03f, 0.012f, 16, 0.004f).pop();
    m.push().move(0, -grip - 0.01f, 0).ball(0.022f, 0.022f, 0.022f, 10, 8).pop();
    m.col(C(j, "grip", 0x2b1d14)).mat(K_LEATHER, 0.75f);
    m.push().move(0, -grip, 0).cyl(0.016f, grip + 0.03f, 10, 0.003f).pop();
    in.reach = L; in.twoHanded = two; in.offhand = two ? -0.16f : 0;
}
void dagger(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 0.32f);
    bool rev = j.boolean("reverse", false);
    m.push();
    if (rev) m.rx(PI);
    m.col(C(j, "metal", 0xb8c0c9)).mat(K_STEEL, 0.22f, 1);
    blade(m, {{0.03f, 0.022f, 0.005f}, {L * 0.5f, 0.02f, 0.0045f}, {L, 0.001f, 0.001f}});
    m.col(C(j, "guard", 0x30343a)).mat(K_STEEL, 0.5f, 1);
    m.push().move(0, 0.024f, 0).box(0.02f, 0.012f, 0.07f, 0.004f).pop();
    m.col(C(j, "grip", 0x1a1a1e)).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.1f, 0).cyl(0.014f, 0.12f, 8, 0.003f).pop();
    m.pop();
    in.reach = L;
}
void bow(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 1.35f), bend = j.f("bend", 0.2f);
    m.col(C(j, "wood", 0x6e4526)).mat(K_WOOD, 0.5f);
    std::vector<Vec3> pts;
    for (int i = 0; i <= 14; i++) { f32 t = i / 14.0f * 2 - 1; pts.push_back({0, t * L * 0.5f, bend * (t * t) - 0.02f * (1 - t * t)}); }
    m.tube(pts, [](f32 t) { f32 u = mabs(t * 2 - 1); return 0.018f - 0.010f * u * u; }, {8, 2});
    m.col(C(j, "grip", 0x7a2a22)).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.07f, -0.02f).cyl(0.021f, 0.14f, 10, 0.004f).pop();
    m.col(C(j, "string", 0xe8e2d0)).mat(K_SILK, 0.6f);
    m.tube({{0, -L * 0.5f, bend}, {0, L * 0.5f, bend}}, 0.0035f, {5, 0, 1});
    in.reach = L * 0.5f; in.muzzle = {0, 0, -0.3f};
}
void shield(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.36f);
    m.push().move(0, 0, -0.045f).rx(-PI / 2);
    m.col(C(j, "color", 0x7b8a99)).mat(K_STEEL, 0.4f, 1);
    m.lathe({{0, 0.035f}, {r * 0.25f, 0.03f}, {r * 0.8f, 0.012f}, {r, 0.0f}, {r, -0.012f}, {r * 0.8f, -0.004f}, {0, 0.012f}}, {28});
    m.col(C(j, "trim", 0xc8a24a)).mat(K_GOLD, 0.35f, 1);
    m.push().move(0, 0.008f, 0).torus(r * 0.97f, 0.016f, 28, 6).pop();
    m.push().move(0, 0.03f, 0).ball(r * 0.22f, 0.04f, r * 0.22f, 14, 8).pop();
    if (j.boolean("fold", false)) for (int i = 0; i < 6; i++) m.push().ry(i * TAU / 6).move(r * 0.55f, 0.022f, 0).box(r * 0.62f, 0.006f, 0.012f, 0.002f).pop();
    m.pop();
    in.reach = r; in.box = {{-r, -r, -0.08f}, {r, r, 0.02f}};
}
void axe(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 0.85f);
    m.col(C(j, "shaft", 0x5a3a22)).mat(K_WOOD, 0.6f);
    m.push().move(0, -0.18f, 0).cyl(0.018f, L + 0.18f, 10, 0.004f).pop();
    m.col(C(j, "metal", 0xaab3bd)).mat(K_STEEL, 0.3f, 1);
    m.push().move(0, L - 0.1f, -0.02f).rz(PI / 2);
    m.extrude({{-0.1f, 0.0f}, {-0.13f, -0.16f}, {0, -0.21f}, {0.13f, -0.16f}, {0.1f, 0.0f}, {0.04f, 0.04f}, {-0.04f, 0.04f}}, 0.016f, 0.006f);
    m.pop();
    in.reach = L; in.twoHanded = L > 1.1f; in.offhand = in.twoHanded ? -0.3f : 0;
}
void staff(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 1.8f);
    m.col(C(j, "shaft", 0x4a3423)).mat(K_WOOD, 0.6f);
    m.push().move(0, -L * 0.4f, 0).cyl(0.02f, L, 10, 0.005f).pop();
    if (j.has("orb")) { m.glow((u32)0, 4); m.c = j["orb"].color(); m.push().move(0, L * 0.6f + 0.05f, 0).ball(0.06f).pop(); }
    in.reach = L * 0.6f; in.twoHanded = true; in.offhand = -0.4f;
}
void gun(Mesher& m, const Json& j, PropInfo& in, const std::string& type) {
    Rgb8 body = C(j, "color", 0x2a2d31), acc = C(j, "accent", 0x4b4f55);
    bool rifle = type == "rifle", smg = type == "smg", shot = type == "shotgun";
    f32 len = j.f("length", rifle ? 0.86f : shot ? 0.95f : smg ? 0.5f : 0.2f);
    m.col(body).mat(K_STEEL, 0.55f, 0.5f);          // 烤漆的槍身：不是鏡面金屬，暗處才看得出形狀
    f32 bh = rifle || shot ? 0.06f : 0.045f, bodyL = rifle ? 0.42f : shot ? 0.4f : smg ? 0.3f : 0.17f;
    m.push().move(0, 0.045f, -bodyL * 0.5f + 0.05f).box(0.034f, bh, bodyL, 0.008f).pop();
    f32 barrelL = len - bodyL + 0.04f;
    m.push().move(0, 0.052f, -bodyL + 0.05f).rx(-PI / 2).cyl(shot ? 0.014f : 0.009f, barrelL, 10, 0.002f).pop();
    if (rifle || shot) m.push().move(0, 0.03f, -bodyL + 0.02f - barrelL * 0.35f).box(0.036f, 0.036f, barrelL * 0.6f, 0.01f).pop();
    m.col(acc).mat(K_LEATHER, 0.8f);
    m.push().move(0, -0.035f, 0.012f).rx(0.25f).box(0.028f, 0.1f, 0.036f, 0.008f).pop();
    if (rifle || smg) m.push().move(0, -0.045f, -0.14f).rx(-0.12f).box(0.024f, smg ? 0.16f : 0.12f, 0.045f, 0.006f).pop();
    if (rifle || shot || smg) { m.col(shot ? hexrgb(0x5a3a22) : body).mat(shot ? K_WOOD : K_STEEL, 0.6f, shot ? 0 : 0.8f); m.push().move(0, 0.03f, 0.2f).rx(0.06f).box(0.03f, 0.07f, 0.26f, 0.01f).pop(); }
    if (rifle) { m.col(acc).mat(K_STEEL, 0.4f, 1); m.push().move(0, 0.095f, -0.1f).rx(-PI / 2).cyl(0.013f, 0.14f, 10, 0.003f).pop(); }
    if (j.has("light")) { m.glow((u32)0, 5); m.c = j["light"].color(); m.push().move(0, 0.03f, -len + 0.06f).box(0.018f, 0.018f, 0.02f, 0.004f).pop(); }
    in.reach = len; in.muzzle = {0, 0.052f, -len + 0.01f}; in.twoHanded = rifle || shot || smg; in.offhand = 0;
}

// ---------- 場景 ----------
// PolyMesh 做好的零件加進 Mesher（套用 Mesher 目前的位置）
void emit(Mesher& m, const PolyMesh& pm) { Mesh t; pm.toMesh(t); m.add(t); }
PMat pmat(Rgb8 c, u8 kind, f32 rough, f32 metal = 0, f32 hard = 40) { PMat x; x.c = c; x.kind = kind; x.rough = (u8)(msat(rough) * 255); x.metal = (u8)(msat(metal) * 255); x.hard = hard; return x; }
void tintFrom(PolyMesh& pm, u32 v0, f32 t) { for (size_t i = v0; i < pm.v.size(); i++) pm.v[i].tint *= t; }

void rock(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 1.0f);
    u32 seed = (u32)j.i("seed", 1);
    Rng r(seed);
    std::string shape = j.str("shape", "boulder");
    Vec3 rad(s * r.range(0.7f, 1.1f), s * r.range(0.45f, 0.8f), s * r.range(0.7f, 1.1f));
    if (shape == "slab") rad = Vec3(s * r.range(0.95f, 1.3f), s * r.range(0.24f, 0.38f), s * r.range(0.7f, 1.0f));
    else if (shape == "spire") rad = Vec3(s * r.range(0.42f, 0.58f), s * r.range(1.3f, 1.9f), s * r.range(0.42f, 0.58f));
    const int NC = 7;
    Vec3 cut[NC];
    f32 cd[NC];
    for (int i = 0; i < NC; i++) { cut[i] = norm(Vec3(r.range(-1, 1), r.range(-0.2f, 1), r.range(-1, 1))); cd[i] = r.range(0.55f, 0.88f); }
    Rgb8 base = C(j, "color", 0x7d7a72), moss = C(j, "moss", 0x5f6b3a);
    bool hasMoss = j.has("moss");
    f32 rough = j.f("roughness", 1), strata = j.f("strata", shape == "slab" ? 0.6f : 0.25f);
    m.col(base).mat(K_STONE, 0.9f);
    Vec3 c0(0, rad.y * 0.55f, 0);
    f32 mn = mmin(rad.x, mmin(rad.y, rad.z)), k = 1 / s;
    MeshSdfOpt o;
    o.color = [&](Vec3 p, Vec3 n) {
        f32 t = 1 + 0.2f * fbm3(p * (2.2f * k), 3, seed + 3) - 0.22f * msmooth(0.55f, 0.9f, ridged3(p * (3.2f * k), 3, seed + 5));
        t *= 0.86f + 0.14f * msat(p.y / (rad.y * 1.2f) + 0.2f);                     // 靠近地面的地方比較髒
        Rgb8 c = base;
        if (hasMoss) c = mixrgb(c, moss, msmooth(0.5f, 0.82f, n.y + 0.3f * fbm3(p * (3.0f * k), 2, seed + 8)));
        return Rgb8{(u8)mclamp(c.r * t, 0.0f, 255.0f), (u8)mclamp(c.g * t, 0.0f, 255.0f), (u8)mclamp(c.b * t, 0.0f, 255.0f)};
    };
    m.sdf([&](Vec3 p) {
        f32 d = sd::ell(p, c0, rad);
        for (int i = 0; i < NC; i++) d = sd::sub(d, -(dot(p - c0, cut[i]) - cd[i] * mn), 0.06f * s);
        d -= fbm3(p * (1.5f * k), 4, seed) * 0.085f * s * rough;                        // 大塊的起伏
        d += (ridged3(p * (3.4f * k), 3, seed + 5) - 0.45f) * 0.03f * s * rough;         // 裂紋
        d += msin(p.y * (15.0f * k) + fbm3(p * (1.1f * k), 2, seed + 2) * 5) * 0.012f * s * strata;   // 一層一層的岩理
        return mmax(d, -p.y - 0.05f);
    }, Vec3(-rad.x * 1.15f, -0.1f, -rad.z * 1.15f), Vec3(rad.x * 1.15f, rad.y * 1.75f, rad.z * 1.15f), mmax(s * 0.105f, 0.03f), o);      // 遠的版本由減面產生，形狀才接得起來
    in.box = {{-rad.x * 0.8f, 0, -rad.z * 0.8f}, {rad.x * 0.8f, rad.y * 1.3f, rad.z * 0.8f}};
    if (!m.out.v.empty()) {         // 外框不能比石頭本身大：子彈不該被石頭上方的空氣擋下來
        Aabb mb = m.out.bounds();
        for (int k = 0; k < 3; k++) { in.box.lo[k] = mmax(in.box.lo[k], k == 1 ? 0.0f : mb.lo[k]); in.box.hi[k] = mmin(in.box.hi[k], mb.hi[k]); }
    }
    in.albedo = base;
}
void grass(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 0.45f);
    Rng r((u32)j.i("seed", 1));
    Rgb8 a = C(j, "color", 0x6f8a3c), b = C(j, "tip", 0xa8b25a);
    int n = j.i("blades", 9);
    for (int i = 0; i < n; i++) {
        f32 ang = r.f() * TAU, rr = r.f() * s * 0.5f, hh = s * r.range(0.6f, 1.2f), w = s * 0.07f;
        Vec3 base(mcos(ang) * rr, 0, msin(ang) * rr), lean(r.range(-0.3f, 0.3f), 1, r.range(-0.3f, 0.3f));
        Vec3 side = norm(cross(lean, Vec3(mcos(ang * 3), 0, msin(ang * 3)))) * w, tip = base + norm(lean) * hh;
        Vec3 nn = norm(cross(side, tip - base));
        m.mat(K_GRASS, 0.8f, 0, 0);
        u32 v0 = m.v(base - side, nn, 0.5f, a), v1 = m.v(base + side, nn, 0.5f, a);
        m.mat(K_GRASS, 0.8f, 0, 1);
        u32 v2 = m.v(tip, nn, 1, b);
        m.tri(v0, v1, v2);
    }
    m.out.twoSided = true;
    in.solid = false; in.albedo = a; in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s, s * 0.5f}};
}
void crate(Mesher& m, const Json& j, PropInfo& in) {
    f32 s = j.f("size", 1.0f);
    bool metal = j.str("material", "wood") == "metal";
    int lod = j.i("lod", 0);
    Rng r((u32)j.i("seed", 1), 2);
    Rgb8 body = C(j, "color", metal ? 0x5d6b62 : 0x8a6a42), trim = C(j, "trim", metal ? 0x3c4640 : 0x6b4f30);
    PolyMesh pm;
    u16 mb = pm.mat(pmat(body, metal ? K_STEEL : K_WOOD, metal ? 0.55f : 0.8f, metal ? 0.7f : 0));
    u16 mt = pm.mat(pmat(trim, metal ? K_RUST : K_WOOD, 0.7f, metal ? 0.8f : 0));
    const f32 pl = s * 0.47f, th = s * 0.03f, gap = s * 0.004f;
    const Vec3 c(0, s * 0.5f, 0);
    int n = metal || lod ? 1 : 4;
    for (int ax = 0; ax < 3; ax++) for (int side = -1; side <= 1; side += 2) {       // 六面的木板
        int u = ax == 1 ? 0 : 1, w = 3 - ax - u;
        for (int k = 0; k < n; k++) {
            Vec3 lo, hi;
            lo[ax] = side > 0 ? pl - th : -pl; hi[ax] = lo[ax] + th;
            lo[u] = -pl + 2 * pl * k / n + (n > 1 ? gap : 0); hi[u] = -pl + 2 * pl * (k + 1) / n - (n > 1 ? gap : 0);
            lo[w] = -pl; hi[w] = pl;
            tintFrom(pm, pm.box(lo + c, hi + c, mb), 1 + r.range(-0.13f, 0.1f));
        }
    }
    const f32 fw = s * 0.09f, fc = s * 0.5f - fw * 0.5f;
    for (int a = 0; a < 3; a++) for (int u = -1; u <= 1; u += 2) for (int v = -1; v <= 1; v += 2) {   // 十二根邊框
        Vec3 cc = c, h(fw * 0.5f);
        int b1 = (a + 1) % 3, b2 = (a + 2) % 3;
        cc[b1] += u * fc; cc[b2] += v * fc; h[a] = s * 0.5f;
        tintFrom(pm, pm.box(cc - h, cc + h, mt), 1 + r.range(-0.08f, 0.08f));
    }
    if (!metal && !lod && j.boolean("brace", true)) for (int q = 0; q < 4; q++) {    // 四個側面的斜撐
        PolyMesh b;
        b.mats = pm.mats;
        b.box({-s * 0.56f, -s * 0.04f, -s * 0.011f}, {s * 0.56f, s * 0.04f, s * 0.011f}, mt);
        b.transform(mtranslate(c) * mry(q * PI / 2) * mtranslate({0, 0, -(pl + s * 0.011f)}) * mrz((q & 1) ? PI / 4 : -PI / 4));
        b.mats.clear();
        u32 v0 = (u32)pm.v.size(), f0 = (u32)pm.f.size();
        pm.v.insert(pm.v.end(), b.v.begin(), b.v.end());
        for (PFace f : b.f) { for (int k = 0; k < f.n; k++) f.v[k] += v0; f.root += f0; pm.f.push_back(f); }
    }
    if (!lod) { pm.bevel(s * 0.008f); pm.normalWeight = 2; for (auto& x : pm.mats) x.hard = 180; pm.weather(0.55f, 0.5f, 5 / s, (u32)j.i("seed", 1)); }
    emit(m, pm);
    in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s, s * 0.5f}}; in.albedo = body;
}
void barrel(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.32f), h = j.f("height", 0.9f);
    bool metal = j.str("material", "wood") == "metal";
    int lod = j.i("lod", 0);
    Rng rg((u32)j.i("seed", 1), 4);
    Rgb8 body = C(j, "color", metal ? 0x3f5f7a : 0x7a5633);
    PolyMesh pm;
    u16 mb = pm.mat(pmat(body, metal ? K_STEEL : K_WOOD, 0.6f, metal ? 0.8f : 0, metal ? 40.0f : 22.0f));
    u16 mh = pm.mat(pmat(C(j, "trim", 0x34373b), K_STEEL, 0.5f, 1, 40));
    int staves = metal ? 0 : 14, sides = lod ? 10 : (metal ? 20 : staves * 2);
    auto rad = [&](f32 y) { f32 t = y / h * 2 - 1; return r * (metal ? 1.0f : 1 - 0.14f * t * t); };       // 木桶中間鼓
    std::vector<Vec2> pr;
    pr.push_back({0, 0});
    int rows = lod ? 3 : 8;
    for (int i = 0; i <= rows; i++) { f32 y = h * i / rows; pr.push_back({rad(y), y}); }
    pr.push_back({rad(h) - r * 0.07f, h}); pr.push_back({rad(h) - r * 0.07f, h - 0.035f}); pr.push_back({0, h - 0.035f});
    u32 v0 = pm.lathe(pr, sides, mb);
    if (staves && !lod) {
        std::vector<f32> tint((size_t)staves);
        for (auto& t : tint) t = 1 + rg.range(-0.14f, 0.1f);
        // 每兩個頂點是一片桶板；板和板之間往內壓出一道縫
        for (size_t i = v0; i < pm.v.size(); i++) {
            PVert& x = pm.v[i];
            f32 rr = msqrt(x.p.x * x.p.x + x.p.z * x.p.z);
            if (rr < r * 0.5f) continue;
            f32 a = matan2(x.p.x, x.p.z);
            if (a < 0) a += TAU;
            int k = (int)(a / TAU * sides + 0.5f) % sides;
            if (k % 2 == 0 && x.p.y > 0.001f) { f32 sck = 1 - 0.02f; x.p.x *= sck; x.p.z *= sck; x.tint *= 0.62f; }
            else x.tint *= tint[(size_t)(k / 2) % staves];
        }
    }
    if (!lod) for (f32 t : {0.12f, 0.38f, 0.62f, 0.88f}) {      // 鐵箍
        f32 y = h * t, w = h * 0.022f, rr = rad(y) + 0.002f;
        if (metal && (t > 0.3f && t < 0.7f)) continue;
        pm.lathe({{rr, y - w}, {rr + 0.008f, y - w}, {rr + 0.008f, y + w}, {rr, y + w}}, sides, mh);
    }
    if (!lod) pm.weather(0.4f, 0.45f, 6, (u32)j.i("seed", 1));
    emit(m, pm);
    in.box = {{-r, 0, -r}, {r, h, r}}; in.albedo = body;
}
void tent(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 2.2f), h = j.f("height", 2.8f);
    m.col(C(j, "color", 0xc9b891)).mat(K_CLOTH, 0.9f);
    m.lathe({{r, 0}, {r * 0.96f, h * 0.42f}, {r * 0.1f, h}, {0, h}}, {12, 70, 0, TAU, [](f32, f32 t) { return 1 + 0.03f * msin(t * 12 * TAU); }});
    m.col(C(j, "trim", 0x8c2f25)).mat(K_CLOTH, 0.85f);
    m.push().move(0, h * 0.42f, 0).torus(r * 0.965f, 0.035f, 24, 5).pop();
    m.col(hexrgb(0x5a3a22)).mat(K_WOOD, 0.7f);
    m.push().move(0, h - 0.05f, 0).cyl(0.035f, 0.5f, 8).pop();
    in.box = {{-r * 0.9f, 0, -r * 0.9f}, {r * 0.9f, h * 0.6f, r * 0.9f}}; in.albedo = hexrgb(0xc9b891);
}
void banner(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 4.2f);
    m.col(hexrgb(0x4a3423)).mat(K_WOOD, 0.7f);
    m.cyl(0.04f, h, 8);
    m.col(C(j, "color", 0xa3261d)).mat(K_SILK, 0.7f, 0, 0);
    m.surf([&](f32 u, f32 v) { return Vec3(0.05f + u * 1.0f, h - 0.15f - v * 1.7f, 0.06f * msin(u * 5 + v * 3) * u); }, 6, 8);
    for (auto& x : m.out.v) if (x.kind == K_SILK) { x.kind = K_LEAF; x.param = (u8)(msat((x.p.x - 0.05f) * 0.9f) * 255); x.rough = 190; }
    m.out.twoSided = true;
    in.box = {{-0.06f, 0, -0.06f}, {0.06f, h, 0.06f}}; in.albedo = C(j, "color", 0xa3261d);
}
void torch(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 1.6f);
    m.col(hexrgb(0x3a3d42)).mat(K_RUST, 0.6f, 1);
    m.lathe({{0, 0}, {0.16f, 0}, {0.05f, 0.08f}, {0.03f, h * 0.8f}, {0.16f, h - 0.1f}, {0.19f, h}, {0.14f, h}, {0.12f, h - 0.06f}, {0, h - 0.06f}}, {10});
    m.glow((u32)0, j.f("power", 7));
    m.c = C(j, "light", 0xff8a3c);
    m.push().move(0, h + 0.07f, 0).ball(0.1f, 0.14f, 0.1f, 8, 6).pop();
    in.box = {{-0.15f, 0, -0.15f}, {0.15f, h, 0.15f}}; in.albedo = hexrgb(0x3a3d42); in.emissive = 3;
}
void fence(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 3.0f), h = j.f("height", 1.1f);
    int lod = j.i("lod", 0);
    Rng r((u32)j.i("seed", 1), 6);
    Rgb8 col = C(j, "color", 0x6b5236);
    PolyMesh pm;
    u16 mw = pm.mat(pmat(col, K_WOOD, 0.85f));
    int posts = mmax(2, (int)(L / 1.4f + 0.5f) + 1);
    for (int i = 0; i < posts; i++) {        // 木樁：上面削尖
        f32 x = -L * 0.5f + 0.1f + (L - 0.2f) * i / (posts - 1), w = 0.055f * r.range(0.9f, 1.15f), hh = h * r.range(0.97f, 1.05f);
        u32 v0 = pm.box({x - w, -0.1f, -w}, {x + w, hh, w}, mw, 1, 2, 1);
        for (size_t k = v0; k < pm.v.size(); k++) if (pm.v[k].p.y > hh - 0.001f) { pm.v[k].p.x = x + (pm.v[k].p.x - x) * 0.45f; pm.v[k].p.z *= 0.45f; } else if (pm.v[k].p.y > 0) pm.v[k].p.y = hh - w * 1.6f;
        tintFrom(pm, v0, 1 + r.range(-0.12f, 0.1f));
    }
    for (f32 y : {h * 0.42f, h * 0.8f}) {    // 兩道橫木，稍微歪一點
        PolyMesh b;
        b.mats = pm.mats;
        b.box({-L * 0.5f, -0.045f, -0.016f}, {L * 0.5f, 0.045f, 0.016f}, mw, 4, 1, 1);
        b.transform(mtranslate({0, y + r.range(-0.02f, 0.02f), -0.06f}) * mrz(r.range(-0.012f, 0.012f)));
        tintFrom(b, 0, 1 + r.range(-0.12f, 0.08f));
        u32 v0 = (u32)pm.v.size(), f0 = (u32)pm.f.size();
        pm.v.insert(pm.v.end(), b.v.begin(), b.v.end());
        for (PFace f : b.f) { for (int k = 0; k < f.n; k++) f.v[k] += v0; f.root += f0; pm.f.push_back(f); }
    }
    if (!lod) { pm.bevel(0.007f); pm.normalWeight = 2; for (auto& x : pm.mats) x.hard = 180; pm.weather(0.5f, 0.5f, 5, (u32)j.i("seed", 1)); }
    emit(m, pm);
    in.box = {{-L * 0.5f, 0, -0.08f}, {L * 0.5f, h, 0.08f}}; in.albedo = col;
}
void wallBlock(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 4.0f), h = j.f("height", 3.0f), t = j.f("thick", 0.6f);
    u8 kind = (u8)mmax(kindByName(j.str("material", "stone").c_str()), 0);
    int lod = j.i("lod", 0);
    Rgb8 col = C(j, "color", 0x8b8478);
    bool crenel = j.boolean("crenel", false);
    if (j.str("style", "") == "palisade") {                   // 木柵：一根根削尖的原木緊緊排在一起，內側兩道橫木
        Rng r((u32)j.i("seed", 1), 8);
        Rgb8 wood = C(j, "color", 0x6e5539);
        f32 rad = j.f("log", 0.15f);
        int n = mmax(2, (int)(L / (rad * 1.9f) + 0.5f)), sides = lod >= 2 ? 3 : lod ? 5 : 8;
        f32 step = L / n;
        PolyMesh pm;
        u16 ml = pm.mat(pmat(wood, K_BARK, 0.9f, 0, 40)), mc = pm.mat(pmat(mixrgb(wood, hexrgb(0xd9c9a3), 0.55f), K_WOOD, 0.8f, 0, 40));
        for (int i = 0; i < n; i++) {
            f32 x = -L * 0.5f + step * (i + 0.5f), rr = rad * r.range(0.86f, 1.08f), hh = h * r.range(0.93f, 1.05f);
            f32 lean = r.range(-0.03f, 0.03f), zz = r.range(-0.03f, 0.03f), tip = rr * r.range(1.6f, 2.3f);
            std::vector<Vec3> path = {{x, -0.15f, zz}, {x + lean * 0.5f, hh * 0.5f, zz}, {x + lean, hh - tip, zz}};
            if (lod >= 2) path.erase(path.begin() + 1);          // 最遠的版本：三角柱加一個尖頂，輪廓還在
            u32 v0 = pm.sweep(path, [&](f32 t) { return rr * (1.04f - 0.1f * t); }, sides, ml, false, false);
            tintFrom(pm, v0, 1 + r.range(-0.2f, 0.14f));
            // 削尖的頂：顏色是淺的木心
            std::vector<Vec3> top = {{x + lean, hh - tip, zz}, {x + lean, hh, zz}};
            u32 v1 = pm.sweep(top, [&](f32 t) { return mmax(rr * 0.94f * (1 - t), 0.012f); }, sides, mc, false, true);
            tintFrom(pm, v1, 1 + r.range(-0.12f, 0.1f));
        }
        if (lod < 2) for (int k = 0; k < 2; k++) {              // 橫木
            f32 y = k ? h * 0.72f : h * 0.3f;
            u32 v0 = pm.box({-L * 0.5f, y - 0.07f, rad * 0.75f}, {L * 0.5f, y + 0.07f, rad * 0.75f + 0.11f}, ml);
            tintFrom(pm, v0, 0.9f);
        }
        if (!lod) pm.weather(0.3f, 0.5f, 2.5f, (u32)j.i("seed", 1));
        emit(m, pm);
        f32 th = j.f("thick", 0.4f);
        in.box = {{-L * 0.5f, 0, -th * 0.5f}, {L * 0.5f, h, th * 0.5f}}; in.albedo = wood;
        return;
    }
    if (lod || !j.boolean("blocks", kind == K_STONE)) {       // 一整塊（遠的版本，或不是石牆）
        m.col(col).mat(kind, 0.85f, 0, j.f("tile", 0.5f));
        m.slab({-L * 0.5f, 0, -t * 0.5f}, {L * 0.5f, h, t * 0.5f}, 0.03f);
        if (crenel) for (f32 x = -L * 0.5f + 0.4f; x < L * 0.5f; x += 0.9f) m.slab({x - 0.25f, h, -t * 0.5f}, {x + 0.25f, h + 0.5f, -t * 0.5f + 0.25f}, 0.02f);
    } else {                                                  // 一塊一塊砌起來的石牆
        Rng r((u32)j.i("seed", 1), 8);
        PolyMesh pm;
        u16 ms = pm.mat(pmat(col, kind, 0.85f)), mm = pm.mat(pmat(mixrgb(col, hexrgb(0x2a2824), 0.55f), K_STONE, 0.95f));
        pm.box({-L * 0.5f, 0, -t * 0.5f + 0.03f}, {L * 0.5f, h - 0.02f, t * 0.5f - 0.03f}, mm);      // 灰縫
        int rows = mmax(1, (int)(h / j.f("course", 0.45f) + 0.5f));
        f32 bh = h / rows, g = 0.012f;
        for (int row = 0; row < rows; row++) {
            f32 x = -L * 0.5f, y = bh * row;
            bool first = true;
            while (x < L * 0.5f - 1e-4f) {
                f32 w = bh * r.range(1.3f, 2.3f);
                if (first && (row & 1)) w *= 0.5f;
                first = false;
                if (x + w > L * 0.5f - bh * 0.6f) w = L * 0.5f - x;
                f32 jz = r.range(0.0f, 0.022f);
                u32 v0 = pm.box({x + (x > -L * 0.5f + 1e-4f ? g : 0), y + (row ? g : -0.05f), -t * 0.5f - jz}, {x + w - (x + w < L * 0.5f - 1e-4f ? g : 0), y + bh - g, t * 0.5f + jz}, ms);
                tintFrom(pm, v0, 1 + r.range(-0.16f, 0.12f));
                x += w;
            }
        }
        if (crenel) for (f32 x = -L * 0.5f + 0.4f; x < L * 0.5f; x += 0.9f) tintFrom(pm, pm.box({x - 0.25f, h - g, -t * 0.5f}, {x + 0.25f, h + 0.5f, -t * 0.5f + 0.25f}, ms), 1 + r.range(-0.12f, 0.1f));
        pm.bevel(0.022f); pm.normalWeight = 2; for (auto& x : pm.mats) x.hard = 180;
        pm.weather(0.45f, 0.55f, 2.2f, (u32)j.i("seed", 1));
        emit(m, pm);
    }
    in.box = {{-L * 0.5f, 0, -t * 0.5f}, {L * 0.5f, h, t * 0.5f}}; in.albedo = col;
}
void pillar(Mesher& m, const Json& j, PropInfo& in) {
    f32 r = j.f("radius", 0.35f), h = j.f("height", 4.0f);
    u8 kind = (u8)mmax(kindByName(j.str("material", "stone").c_str()), 0);
    int lod = j.i("lod", 0), sides = j.i("sides", 12);
    int flutes = lod ? 0 : mclamp(j.i("flutes", kind == K_STONE && sides >= 10 ? 16 : 0), 0, 32);
    Rgb8 col = C(j, "color", 0xa39c8e);
    f32 b = r * 0.42f;                                   // 柱礎、柱頭的高度
    if (!lod && sides >= 10) {                           // 方形的底座與頂板，邊緣倒角
        PolyMesh pm;
        u16 ms = pm.mat(pmat(col, kind, 0.8f));
        pm.box({-r * 1.38f, 0, -r * 1.38f}, {r * 1.38f, b * 0.55f, r * 1.38f}, ms);
        pm.box({-r * 1.3f, h - b * 0.5f, -r * 1.3f}, {r * 1.3f, h, r * 1.3f}, ms);
        pm.bevel(r * 0.045f); pm.normalWeight = 2; pm.mats[ms].hard = 180;
        pm.weather(0.4f, 0.4f, 3, 7);
        emit(m, pm);
    }
    m.col(col).mat(kind, 0.8f);
    MeshLatheOpt o;
    o.seg = flutes ? flutes * 4 : sides; o.hard = 40;
    f32 y0 = b * 1.45f, y1 = h - b * 1.5f;
    if (flutes) o.flute = [=](f32 a, f32 y) { f32 k = msmooth(y0, y0 + r * 0.5f, y) * (1 - msmooth(y1 - r * 0.5f, y1, y)); f32 c = 0.5f + 0.5f * mcos(a * flutes); return 1 - 0.055f * k * c * c; };
    if (lod || sides < 10) m.lathe({{0, 0}, {r * 1.3f, 0}, {r * 1.3f, 0.15f}, {r, 0.25f}, {r * 0.92f, h - 0.3f}, {r * 1.25f, h - 0.15f}, {r * 1.25f, h}, {0, h}}, {sides, 40});
    else m.lathe({{r * 1.24f, b * 0.5f}, {r * 1.28f, b * 0.75f}, {r * 1.2f, b}, {r * 1.08f, b * 1.1f}, {r * 1.12f, b * 1.3f}, {r, y0}, {r * 0.985f, h * 0.35f}, {r * 0.9f, y1},
                  {r * 0.98f, h - b * 1.35f}, {r * 0.92f, h - b * 1.2f}, {r * 1.0f, h - b * 1.05f}, {r * 1.24f, h - b * 0.55f}, {r * 1.26f, h - b * 0.45f}}, o);
    in.box = {{-r, 0, -r}, {r, h, r}}; in.albedo = col;
}
void lamp(Mesher& m, const Json& j, PropInfo& in) {
    std::string style = j.str("style", "post");
    Rgb8 lc = C(j, "light", 0xfff1d0);
    if (style == "ceiling") {
        f32 L = j.f("length", 1.2f);
        m.col(hexrgb(0x55595e)).mat(K_STEEL, 0.5f, 0.9f);
        m.push().move(0, -0.04f, 0).box(L + 0.08f, 0.06f, 0.22f, 0.01f).pop();
        m.glow((u32)0, j.f("power", 8)); m.c = lc;
        m.push().move(0, -0.08f, 0).box(L, 0.03f, 0.14f, 0.008f).pop();
        in.box = {{-L * 0.5f, -0.1f, -0.1f}, {L * 0.5f, 0, 0.1f}}; in.solid = false;
    } else {
        f32 h = j.f("height", 3.2f);
        m.col(hexrgb(0x2f3236)).mat(K_STEEL, 0.5f, 1);
        m.lathe({{0, 0}, {0.14f, 0}, {0.06f, 0.2f}, {0.04f, h - 0.3f}, {0.07f, h - 0.25f}, {0, h - 0.25f}}, {8});
        m.push().move(0, h, 0).cone(0.2f, 0.12f, 8).pop();
        m.glow((u32)0, j.f("power", 8)); m.c = lc;
        m.push().move(0, h - 0.12f, 0).ball(0.1f, 0.12f, 0.1f, 8, 6).pop();
        in.box = {{-0.1f, 0, -0.1f}, {0.1f, h, 0.1f}};
    }
    in.albedo = hexrgb(0x55595e); in.emissive = 4;
}
void machine(Mesher& m, const Json& j, PropInfo& in) {
    f32 w = j.f("width", 1.2f), h = j.f("height", 1.8f), d = j.f("depth", 0.7f);
    Rng r((u32)j.i("seed", 1));
    m.col(C(j, "color", 0x59636b)).mat(K_STEEL, 0.55f, 0.7f);
    m.slab({-w * 0.5f, 0, -d * 0.5f}, {w * 0.5f, h, d * 0.5f}, 0.03f);
    m.col(hexrgb(0x30363b)).mat(K_STEEL, 0.4f, 0.9f);
    m.slab({-w * 0.42f, h * 0.45f, -d * 0.5f - 0.02f}, {w * 0.42f, h * 0.9f, -d * 0.5f}, 0.01f);
    for (int i = 0; i < 5; i++) {
        m.glow((u32)0, r.range(3, 7)); m.c = r.chance(0.5f) ? C(j, "light", 0x38e0a0) : hexrgb(0xff5a3a);
        m.slab({-w * 0.36f + i * w * 0.16f, h * 0.55f, -d * 0.5f - 0.03f}, {-w * 0.36f + i * w * 0.16f + 0.05f, h * 0.55f + 0.035f + r.f() * 0.2f, -d * 0.5f - 0.02f});
    }
    in.box = {{-w * 0.5f, 0, -d * 0.5f}, {w * 0.5f, h, d * 0.5f}}; in.albedo = hexrgb(0x59636b); in.emissive = 0.5f;
}
void pipe(Mesher& m, const Json& j, PropInfo& in) {
    f32 L = j.f("length", 4.0f), r = j.f("radius", 0.12f);
    m.col(C(j, "color", 0x8a6f52)).mat(K_RUST, 0.5f, 1);
    m.push().move(-L * 0.5f, 0, 0).rz(-PI / 2).cyl(r, L, 12, 0).pop();
    for (f32 x = -L * 0.5f + 0.3f; x < L * 0.5f; x += 1.2f) m.push().move(x, 0, 0).rz(-PI / 2).cyl(r * 1.3f, 0.07f, 12, 0.01f).pop();
    in.solid = false; in.box = {{-L * 0.5f, -r, -r}, {L * 0.5f, r, r}}; in.albedo = m.c;
}
void door(Mesher& m, const Json& j, PropInfo& in) {
    f32 w = j.f("width", 1.4f), h = j.f("height", 2.3f);
    m.col(C(j, "color", 0x6f7a82)).mat(K_STEEL, 0.5f, 0.8f);
    m.slab({-w * 0.5f, 0, -0.05f}, {w * 0.5f, h, 0.05f}, 0.02f);
    m.col(hexrgb(0x3a4046)).mat(K_STEEL, 0.4f, 1);
    m.slab({-w * 0.5f + 0.12f, h * 0.55f, -0.065f}, {w * 0.5f - 0.12f, h - 0.15f, 0.065f}, 0.01f);
    m.glow(0xff3b30, 5);
    m.slab({w * 0.5f - 0.1f, h * 0.45f, -0.07f}, {w * 0.5f - 0.05f, h * 0.5f, 0.07f});
    in.box = {{-w * 0.5f, 0, -0.06f}, {w * 0.5f, h, 0.06f}}; in.albedo = hexrgb(0x6f7a82);
}
void tower(Mesher& m, const Json& j, PropInfo& in) {
    f32 h = j.f("height", 7.0f), w = j.f("width", 2.6f);
    m.col(C(j, "color", 0x6b5236)).mat(K_WOOD, 0.85f);
    for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) m.tube({{sx * w * 0.62f, 0, sz * w * 0.62f}, {sx * w * 0.45f, h, sz * w * 0.45f}}, 0.1f, {7, 0, 1});
    m.slab({-w * 0.6f, h, -w * 0.6f}, {w * 0.6f, h + 0.14f, w * 0.6f}, 0.02f);
    for (int s = 0; s < 4; s++) m.push().ry(s * PI / 2).slab({-w * 0.6f, h + 0.14f, w * 0.55f}, {w * 0.6f, h + 1.0f, w * 0.6f}, 0.01f).pop();
    m.col(C(j, "roof", 0x7a2f25)).mat(K_CLOTH, 0.9f);
    m.push().move(0, h + 2.2f, 0).ry(PI / 4).lathe({{w * 1.0f, 0}, {w * 0.5f, 0.6f}, {0, 1.2f}}, {4, 20}).pop();
    for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) { m.col(hexrgb(0x6b5236)).mat(K_WOOD, 0.85f); m.push().move(sx * w * 0.55f, h + 0.14f, sz * w * 0.55f).cyl(0.06f, 2.1f, 6).pop(); }
    in.box = {{-w * 0.6f, 0, -w * 0.6f}, {w * 0.6f, h + 1, w * 0.6f}}; in.albedo = hexrgb(0x6b5236);
}
}  // namespace

bool isWeapon(const std::string& t) {
    static const char* w[] = {"spear", "sword", "greatsword", "katana", "dagger", "bow", "shield", "axe", "staff", "rifle", "pistol", "smg", "shotgun", "arrow"};
    for (auto x : w) if (t == x) return true;
    return false;
}

void propLod(const Json& spec, const Mesh& full, Mesh& lod, Mesh* far) {
    lod = full;
    if (far) *far = full;
    if (full.tris() <= 120) return;
    auto simpler = [&](int level, Mesh& out, size_t than) {      // 生成器自己做的簡化版，比 than 省四分之一以上才用
        Json lo = spec;
        lo.set("lod", level);
        Mesh ml;
        if (!buildProp(lo, ml) || ml.tris() >= than * 3 / 4) return false;
        out = std::move(ml);
        return true;
    };
    if (simpler(1, lod, full.tris())) { if (lod.tris() > 600 && !lod.twoSided) decimate(lod, mmax(lod.tris() / 2, (size_t)400), 0.02f); }
    else decimate(lod, mmax(full.tris() * 3 / 10, (size_t)100), 0.03f);
    if (!far) return;
    *far = lod;
    if (lod.tris() <= 160) return;
    if (!simpler(2, *far, lod.tris())) {
        decimate(*far, mmax(lod.tris() / 4, (size_t)60), 0.02f);
        if (far->tris() > lod.tris() * 4 / 5) *far = lod;       // 省不了多少（方方正正的東西再減就變形了）：直接沿用中距離的
    }
}

namespace {
void lintWalk(const Json& j, const std::string& path, bool isMods, JsonTrace& t, std::vector<std::string>& warn) {
    if (j.isArr()) {
        for (size_t i = 0; i < j.a.size(); i++) {
            const Json& x = j.a[i];
            std::string p = path + "[" + std::to_string(i) + "]";
            if (isMods && x.isObj() && !x.k.empty()) {        // 修改器：第一個鍵是修改器的名字（不是欄位），它的值可能是一個零件（scatter）
                lintWalk(x.a[0], p + "." + x.k[0], false, t, warn);
                for (size_t q = 1; q < x.k.size(); q++) {
                    if (!t.used(x.k[q]) && x.k[q] != "note") warn.push_back(p + "." + x.k[q] + "：這個欄位沒有被用到（拼錯了，或這個修改器沒有這個選項）");
                    lintWalk(x.a[q], p + "." + x.k[q], false, t, warn);
                }
            } else lintWalk(x, p, false, t, warn);
        }
        return;
    }
    if (!j.isObj()) return;
    for (size_t i = 0; i < j.k.size(); i++) {
        const std::string& key = j.k[i];
        std::string p = path.empty() ? key : path + "." + key;
        if (key == "note" || key == "name" || key == "comment" || (!key.empty() && key[0] == '_')) continue;      // 給人看的註記
        if (!t.used(key)) warn.push_back(p + "：這個欄位沒有被用到（拼錯了，或這種東西沒有這個選項）");
        lintWalk(j.a[i], p, key == "mods", t, warn);
    }
}
}  // namespace

bool lintProp(const Json& spec, std::vector<std::string>& warn, std::string* err, size_t* tris) {
    JsonTrace t;
    Mesh m, m1;
    PropInfo in;
    std::string e;
    if (!buildProp(spec, m, &in, &e)) { if (err) *err = e; return false; }
    if (tris) *tris = m.tris();
    Json lo = spec;                // 遠距離版本才會讀的欄位也算有用到
    lo.set("lod", 1);
    buildProp(lo, m1, &in, &e);
    t.note("seed"); t.note("lod"); t.note("scale");       // 世界會讀的：variants 換種子、遠近版本
    lintWalk(spec, "", false, t, warn);
    return true;
}

const char* propTypes() {
    return "spear,sword,greatsword,katana,dagger,bow,shield,axe,staff,rifle,pistol,smg,shotgun,arrow,"
           "rock,tree,pine,bush,grass,crate,barrel,tent,banner,torch,fence,wall,pillar,lamp,machine,pipe,door,tower,model";
}

bool buildProp(const Json& j, Mesh& out, PropInfo* info, std::string* err) {
    Mesher m;
    PropInfo in;
    std::string t = j.str("type", "");
    if (t == "spear") spear(m, j, in);
    else if (t == "sword") sword(m, j, in, 0.92f, 0.055f, false);
    else if (t == "greatsword") sword(m, j, in, 1.55f, 0.13f, true);
    else if (t == "katana") { Json k = j; if (!j.has("curve")) k.set("curve", Json(0.035)); if (!j.has("guard")) k.set("guard", Json("round")); sword(m, k, in, 0.95f, 0.034f, true); }
    else if (t == "dagger") dagger(m, j, in);
    else if (t == "bow") bow(m, j, in);
    else if (t == "shield") shield(m, j, in);
    else if (t == "axe") axe(m, j, in);
    else if (t == "staff") staff(m, j, in);
    else if (t == "rifle" || t == "pistol" || t == "smg" || t == "shotgun") gun(m, j, in, t);
    else if (t == "arrow") {
        m.col(hexrgb(0x6e5a3a)).mat(K_WOOD, 0.6f);
        m.push().rx(-PI / 2).cyl(0.007f, 0.75f, 6, 0).pop();
        m.col(hexrgb(0xc9d1da)).mat(K_STEEL, 0.3f, 1);
        m.push().move(0, 0, -0.75f).rx(-PI / 2).cone(0.016f, 0.06f, 6).pop();
        m.col(C(j, "feather", 0xe8e2d0)).mat(K_SILK, 0.8f);
        for (int i = 0; i < 3; i++) m.push().rz(i * TAU / 3).move(0, 0.014f, -0.06f).box(0.002f, 0.024f, 0.1f, 0).pop();
        in.reach = 0.8f;
    }
    else if (t == "model") { if (!buildModel(j, m.out, in, err)) return false; }
    else if (t == "rock") rock(m, j, in);
    else if (t == "tree" || t == "pine" || t == "bush") buildTree(m, j, in, t);
    else if (t == "grass") grass(m, j, in);
    else if (t == "crate") crate(m, j, in);
    else if (t == "barrel") barrel(m, j, in);
    else if (t == "tent") tent(m, j, in);
    else if (t == "banner") banner(m, j, in);
    else if (t == "torch") torch(m, j, in);
    else if (t == "fence") fence(m, j, in);
    else if (t == "wall") wallBlock(m, j, in);
    else if (t == "pillar") pillar(m, j, in);
    else if (t == "lamp") lamp(m, j, in);
    else if (t == "machine") machine(m, j, in);
    else if (t == "pipe") pipe(m, j, in);
    else if (t == "door") door(m, j, in);
    else if (t == "tower") tower(m, j, in);
    else {
        if (err) *err = "沒有「" + t + "」這種道具。可用的：" + propTypes();
        return false;
    }
    if (!in.box.valid()) in.box = m.out.bounds();
    if (j.has("solid")) in.solid = j.boolean("solid", in.solid);       // "solid": false：只是擺著好看，不擋路、不擋子彈（碎石、落葉堆）
    // 場景物件烘一次遮蔽：零件之間的縫、貼地的地方會暗下去（武器拿在手上，不烘）。葉子、草、發光體自己已經給了明暗，不重算
    if (!isWeapon(t) && t != "grass" && !m.out.v.empty()) {
        const Json& ao = j["ao"];
        if (ao.isNull() || ao.boolean(true)) {
            Aabb b = m.out.bounds();
            Vec3 ext = b.hi - b.lo;
            f32 big = mmax(ext.x, mmax(ext.y, ext.z));
            bool lod = j.i("lod", 0) != 0;
            int rays = ao.isObj() ? ao.i("rays", 32) : lod ? 16 : 32;
            f32 dist = ao.isObj() && ao.has("dist") ? ao.f("dist", 0.5f) : mclamp(big * 0.3f, 0.2f, 1.6f);
            f32 strength = ao.isObj() ? ao.f("strength", 0.85f) : 0.85f;
            u32 skip = (1u << K_LEAF) | (1u << K_GRASS) | (1u << K_GLOW);
            bakeAoGround(m.out, 0, rays, dist, strength, skip, j.boolean("ground", b.lo.y > -0.5f && b.lo.y < 0.3f));
        }
    }
    f32 sc = j.f("scale", 1.0f);
    if (sc != 1.0f) { for (auto& v : m.out.v) v.p = v.p * sc; in.reach *= sc; in.box.lo = in.box.lo * sc; in.box.hi = in.box.hi * sc; in.muzzle = in.muzzle * sc; in.offhand *= sc; }
    out = std::move(m.out);
    if (info) *info = in;
    return true;
}

}  // namespace mo
