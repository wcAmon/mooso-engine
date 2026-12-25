#include "mesh.h"

#include <string.h>

#include <algorithm>
#include <unordered_map>

namespace mo {

static const char* KIND_NAMES[K_COUNT] = {"plain", "cloth", "skin", "hair", "leather", "steel", "gold", "glow", "chain", "silk", "gloss",
                                          "wood", "stone", "ground", "leaf", "bark", "snow", "glass", "water", "concrete", "tile", "rust", "grass", "sand"};
const char* kindName(u8 k) { return k < K_COUNT ? KIND_NAMES[k] : "plain"; }
int kindByName(const char* s) {
    for (int i = 0; i < K_COUNT; i++) if (!strcmp(s, KIND_NAMES[i])) return i;
    return -1;
}

static Vec3 xfNormal(const Mat4& m, Vec3 n) {
    Vec3 a(m.m[0], m.m[1], m.m[2]), b(m.m[4], m.m[5], m.m[6]), c(m.m[8], m.m[9], m.m[10]);
    f32 la = dot(a, a), lb = dot(b, b), lc = dot(c, c);
    return norm(a * (n.x / la) + b * (n.y / lb) + c * (n.z / lc));
}
static f32 det3(const Mat4& m) {
    Vec3 a(m.m[0], m.m[1], m.m[2]), b(m.m[4], m.m[5], m.m[6]), c(m.m[8], m.m[9], m.m[10]);
    return dot(a, cross(b, c));
}

void Mesh::append(const Mesh& o, const Mat4* m, int bone) {
    u32 base = (u32)v.size();
    v.reserve(v.size() + o.v.size());
    for (Vtx x : o.v) {
        if (m) { x.p = m->pt(x.p); x.n = xfNormal(*m, x.n); }
        if (bone >= 0) { x.j[0] = (u8)bone; x.j[1] = x.j[2] = x.j[3] = 0; x.w[0] = 255; x.w[1] = x.w[2] = x.w[3] = 0; }
        v.push_back(x);
    }
    bool fl = m && det3(*m) < 0;
    idx.reserve(idx.size() + o.idx.size());
    for (size_t i = 0; i + 2 < o.idx.size(); i += 3) {
        idx.push_back(base + o.idx[i]);
        idx.push_back(base + o.idx[i + (fl ? 2 : 1)]);
        idx.push_back(base + o.idx[i + (fl ? 1 : 2)]);
    }
}

void Mesh::flip() {
    for (size_t i = 0; i + 2 < idx.size(); i += 3) mswap(idx[i + 1], idx[i + 2]);
    for (auto& x : v) x.n = -x.n;
}

namespace {
struct Key3 {
    i32 x, y, z;
    bool operator==(const Key3& o) const { return x == o.x && y == o.y && z == o.z; }
};
struct Key3Hash {
    size_t operator()(const Key3& k) const { return hash3((u32)k.x, (u32)k.y, (u32)k.z); }
};
Key3 quant(Vec3 p, f32 inv) { return {(i32)mround(p.x * inv), (i32)mround(p.y * inv), (i32)mround(p.z * inv)}; }
}  // namespace

void Mesh::recomputeNormals(f32 hardDeg) {
    size_t nt = idx.size() / 3;
    if (!nt) return;
    // 位置相同的頂點算同一點
    std::unordered_map<Key3, u32, Key3Hash> pm;
    std::vector<u32> pid(v.size());
    for (size_t i = 0; i < v.size(); i++) {
        auto it = pm.emplace(quant(v[i].p, 20000.0f), (u32)pm.size()).first;
        pid[i] = it->second;
    }
    size_t np = pm.size();
    std::vector<Vec3> fn(nt);
    std::vector<u32> cnt(np + 1, 0);
    for (size_t t = 0; t < nt; t++) {
        Vec3 a = v[idx[t * 3]].p, b = v[idx[t * 3 + 1]].p, c = v[idx[t * 3 + 2]].p;
        fn[t] = norm(cross(b - a, c - a));
        for (int k = 0; k < 3; k++) cnt[pid[idx[t * 3 + k]] + 1]++;
    }
    for (size_t i = 0; i < np; i++) cnt[i + 1] += cnt[i];
    std::vector<u32> corner(nt * 3), fill(cnt.begin(), cnt.end() - 1);
    for (size_t t = 0; t < nt; t++)
        for (int k = 0; k < 3; k++) corner[fill[pid[idx[t * 3 + k]]]++] = (u32)(t * 3 + k);
    f32 ch = mcos(hardDeg * DEG);
    std::vector<Vtx> nv(nt * 3);
    std::vector<u32> comp;
    std::vector<Vec3> acc;
    for (size_t p = 0; p < np; p++) {
        u32 a0 = cnt[p], a1 = cnt[p + 1], n = a1 - a0;
        comp.resize(n);
        for (u32 i = 0; i < n; i++) comp[i] = i;
        auto find = [&](u32 x) { while (comp[x] != x) x = comp[x] = comp[comp[x]]; return x; };
        // 繞著這一點、共用一條邊又夠平的面併成一組（連得到的都算同一組）
        if (hardDeg < 179.0f) {
            for (u32 i = 0; i < n; i++) {
                u32 ci = corner[a0 + i], ti = ci / 3;
                u32 i1 = pid[idx[ti * 3 + (ci + 1) % 3]], i2 = pid[idx[ti * 3 + (ci + 2) % 3]];
                for (u32 j = i + 1; j < n; j++) {
                    u32 cj = corner[a0 + j], tj = cj / 3;
                    u32 j1 = pid[idx[tj * 3 + (cj + 1) % 3]], j2 = pid[idx[tj * 3 + (cj + 2) % 3]];
                    if ((i1 == j1 || i1 == j2 || i2 == j1 || i2 == j2) && dot(fn[ti], fn[tj]) >= ch) comp[find(i)] = find(j);
                }
            }
        } else {
            for (u32 i = 1; i < n; i++) comp[i] = 0;
        }
        acc.assign(n, Vec3(0));
        for (u32 i = 0; i < n; i++) {
            u32 ci = corner[a0 + i], t = ci / 3, k = ci % 3;
            Vec3 o = v[idx[t * 3 + k]].p, e1 = norm(v[idx[t * 3 + (k + 1) % 3]].p - o), e2 = norm(v[idx[t * 3 + (k + 2) % 3]].p - o);
            acc[find(i)] += fn[t] * macos(dot(e1, e2));      // 用這個角的角度當權重
        }
        for (u32 i = 0; i < n; i++) {
            u32 ci = corner[a0 + i];
            Vtx x = v[idx[ci]];
            x.n = norm(acc[find(i)]);
            nv[ci] = x;
        }
    }
    v.swap(nv);
    for (size_t i = 0; i < idx.size(); i++) idx[i] = (u32)i;
    weld();
}

void Mesh::weld(f32 eps) {
    struct K {
        i32 p[3];
        i8 n[3];
        u8 rest[16];
        bool operator==(const K& o) const { return !memcmp(this, &o, sizeof(K)); }
    };
    struct KH {
        size_t operator()(const K& k) const {
            const u8* b = (const u8*)&k;
            u32 h = 2166136261U;
            for (size_t i = 0; i < sizeof(K); i++) { h ^= b[i]; h *= 16777619U; }
            return h;
        }
    };
    std::unordered_map<K, u32, KH> map;
    std::vector<Vtx> nv;
    std::vector<u32> remap(v.size());
    f32 inv = 1.0f / eps;
    for (size_t i = 0; i < v.size(); i++) {
        const Vtx& x = v[i];
        K k;
        memset(&k, 0, sizeof(k));
        for (int a = 0; a < 3; a++) { k.p[a] = (i32)mround(x.p[a] * inv); k.n[a] = (i8)mround(x.n[a] * 100.0f); }
        u8 r[16] = {x.c.r, x.c.g, x.c.b, x.ao, x.kind, x.rough, x.metal, x.param, x.j[0], x.j[1], x.j[2], x.j[3], x.w[0], x.w[1], x.w[2], x.w[3]};
        memcpy(k.rest, r, 16);
        auto it = map.find(k);
        if (it == map.end()) { it = map.emplace(k, (u32)nv.size()).first; nv.push_back(x); }
        remap[i] = it->second;
    }
    v.swap(nv);
    std::vector<u32> ni;
    ni.reserve(idx.size());
    for (size_t i = 0; i + 2 < idx.size(); i += 3) {
        u32 a = remap[idx[i]], b = remap[idx[i + 1]], c = remap[idx[i + 2]];
        if (a == b || b == c || a == c) continue;
        ni.push_back(a); ni.push_back(b); ni.push_back(c);
    }
    idx.swap(ni);
}

void packVerts(const Mesh& m, std::vector<GpuVtx>& out) {
    out.resize(m.v.size());
    for (size_t i = 0; i < m.v.size(); i++) {
        const Vtx& x = m.v[i];
        GpuVtx& g = out[i];
        g.p[0] = x.p.x; g.p[1] = x.p.y; g.p[2] = x.p.z;
        for (int k = 0; k < 3; k++) g.n[k] = (i8)mround(mclamp(x.n[k], -1.0f, 1.0f) * 127.0f);
        g.n[3] = 0;
        g.c[0] = x.c.r; g.c[1] = x.c.g; g.c[2] = x.c.b; g.c[3] = x.ao;
        g.m[0] = x.kind; g.m[1] = x.rough; g.m[2] = x.metal; g.m[3] = x.param;
        // 權重正規化成總和 255
        int s = x.w[0] + x.w[1] + x.w[2] + x.w[3];
        if (s <= 0) { g.w[0] = 255; g.w[1] = g.w[2] = g.w[3] = 0; }
        else {
            int acc = 0;
            for (int k = 1; k < 4; k++) { g.w[k] = (u8)(x.w[k] * 255 / s); acc += g.w[k]; }
            g.w[0] = (u8)(255 - acc);
        }
        memcpy(g.j, x.j, 4);
    }
}

Vec3 Mesher::nrm(Vec3 n) const { return xfNormal(m, n); }

u32 Mesher::v(Vec3 p, Vec3 n, f32 ao) { return v(p, n, ao, c); }
u32 Mesher::v(Vec3 p, Vec3 n, f32 ao, Rgb8 cc) {
    Vtx x;
    x.p = m.pt(p);
    x.n = nrm(n);
    x.c = cc;
    x.ao = (u8)(msat(ao) * 255);
    x.kind = kind; x.rough = rough; x.metal = metal; x.param = param;
    if (skin) skin(x.p, x.j, x.w);
    else { memcpy(x.j, bj, 4); memcpy(x.w, bw, 4); }
    out.v.push_back(x);
    return (u32)out.v.size() - 1;
}

Mesher& Mesher::surf(const std::function<Vec3(f32, f32)>& fn, int nu, int nv, const SurfOpt& o) {
    int cu = o.loop ? nu : nu + 1;
    std::vector<Vec3> G((size_t)(nv + 1) * cu);
    for (int j = 0; j <= nv; j++)
        for (int i = 0; i < cu; i++) G[(size_t)j * cu + i] = fn(i / (f32)nu, j / (f32)nv);
    auto g = [&](int i, int j) { i = o.loop ? ((i % nu) + nu) % nu : mclamp(i, 0, nu); return G[(size_t)j * cu + i]; };
    std::vector<u32> id(G.size());
    for (int j = 0; j <= nv; j++)
        for (int i = 0; i < cu; i++) {
            Vec3 du = g(i + 1, j) - g(i - 1, j), dv = g(i, mmin(nv, j + 1)) - g(i, mmax(0, j - 1));
            if (len(du) < 1e-6f) { int k = j < nv / 2 ? 1 : -1; du = g(i + 1, j + k) - g(i - 1, j + k); }
            Vec3 n = norm(cross(du, dv));
            if (o.flip) n = -n;
            Vec3 p = g(i, j);
            f32 u = i / (f32)nu, w = j / (f32)nv;
            id[(size_t)j * cu + i] = v(p, n, o.ao ? o.ao(u, w) : 1.0f, o.color ? o.color(u, w, p) : c);
        }
    for (int j = 0; j < nv; j++)
        for (int i = 0; i < nu; i++) {
            int i1 = o.loop ? (i + 1) % nu : i + 1;
            u32 a = id[(size_t)j * cu + i], b = id[(size_t)j * cu + i1], cc = id[(size_t)(j + 1) * cu + i1], d = id[(size_t)(j + 1) * cu + i];
            if (o.flip) quad(a, d, cc, b); else quad(a, b, cc, d);
        }
    return *this;
}

Mesher& Mesher::lathe(const std::vector<Vec2>& pr, const LatheOpt& o) {
    struct Row { Vec2 p, t; int k; };
    std::vector<Row> rows;
    std::vector<Vec2> d;
    int np = (int)pr.size();
    for (int i = 0; i + 1 < np; i++) { Vec2 e = pr[i + 1] - pr[i]; f32 l = len(e); d.push_back(l > 1e-9f ? e * (1 / l) : Vec2(0, 1)); }
    for (int i = 0; i < np; i++) {
        bool ha = i > 0, hb = i < np - 1;
        Vec2 a = ha ? d[i - 1] : d[i], b = hb ? d[i] : d[i - 1];
        if (ha && hb && macos(mclamp(dot(a, b), -1.0f, 1.0f)) / DEG > o.hard) { rows.push_back({pr[i], a, i}); rows.push_back({pr[i], b, i}); }
        else { Vec2 s = a + b; f32 l = len(s); rows.push_back({pr[i], l > 1e-9f ? s * (1 / l) : a, i}); }
    }
    bool full = mabs(o.a1 - o.a0 - TAU) < 1e-6f;
    int seg = o.seg, n = full ? seg : seg + 1;
    std::vector<std::vector<u32>> id(rows.size());
    for (size_t r = 0; r < rows.size(); r++) {
        const Row& R = rows[r];
        f32 h = np > 1 ? R.k / (f32)(np - 1) : 0;
        for (int i = 0; i < n; i++) {
            f32 a = o.a0 + (o.a1 - o.a0) * (i / (f32)seg), s = msin(a), cs = mcos(a), f = o.flute ? o.flute(a, h) : 1.0f;
            id[r].push_back(v({s * R.p.x * f, R.p.y, cs * R.p.x * f}, {s * R.t.y, -R.t.x, cs * R.t.y}, 1, o.color ? o.color(h, a) : c));
        }
    }
    for (size_t j = 0; j + 1 < rows.size(); j++) {
        if (rows[j].k == rows[j + 1].k) continue;
        for (int i = 0; i < seg; i++) {
            u32 a = id[j][i], b = id[j][(i + 1) % n], cc = id[j + 1][(i + 1) % n], e = id[j + 1][i];
            if (pr[rows[j].k].x > 1e-5f) tri(a, b, cc);
            if (pr[rows[j + 1].k].x > 1e-5f) tri(a, cc, e);
        }
    }
    return *this;
}

Mesher& Mesher::cyl(f32 r, f32 h, int seg, f32 bevel, f32 r2) {
    if (r2 < 0) r2 = r;
    f32 b = mmin(mmin(bevel, h / 2.2f), mmin(r / 2.2f, r2 / 2.2f));
    LatheOpt o;
    o.seg = seg;
    if (b > 0) { o.hard = 50; return lathe({{0, 0}, {r - b, 0}, {r, b}, {r2, h - b}, {r2 - b, h}, {0, h}}, o); }
    return lathe({{0, 0}, {r, 0}, {r2, h}, {0, h}}, o);
}

Mesher& Mesher::ball(f32 rx_, f32 ry_, f32 rz_, int seg, int ringsN) {
    if (ry_ < 0) ry_ = rx_;
    if (rz_ < 0) rz_ = rx_;
    SurfOpt o;
    o.loop = true;
    return surf([=](f32 u, f32 w) { f32 a = u * TAU, b = (w - 0.5f) * PI; return Vec3(msin(a) * mcos(b) * rx_, msin(b) * ry_, mcos(a) * mcos(b) * rz_); }, seg, ringsN, o);
}

Mesher& Mesher::torus(f32 R, f32 r, int seg, int s2) {
    SurfOpt o;
    o.loop = true; o.flip = true;
    return surf([=](f32 u, f32 w) { f32 a = u * TAU, b = -w * TAU, q = R + mcos(b) * r; return Vec3(msin(a) * q, msin(b) * r, mcos(a) * q); }, seg, s2, o);
}

Mesher& Mesher::box(f32 w, f32 h, f32 d, f32 bevel) {
    f32 H[3] = {w / 2, h / 2, d / 2};
    f32 b = mmin(mmin(bevel, w / 2.05f), mmin(h / 2.05f, d / 2.05f));
    for (int ax = 0; ax < 3; ax++)
        for (int si = 0; si < 2; si++) {
            f32 s = si ? 1.0f : -1.0f;
            int u = (ax + 1) % 3, vv = (ax + 2) % 3;
            f32 st4[4] = {-1, -0.999f, 0.999f, 1}, st2[2] = {-1, 1};
            const f32* st = b > 0 ? st4 : st2;
            int k = b > 0 ? 4 : 2;
            u32 id[16];
            for (int qi = 0; qi < k; qi++)
                for (int pi = 0; pi < k; pi++) {
                    f32 q = st[qi], p = st[pi];
                    Vec3 cc, n;
                    cc[ax] = s * H[ax]; cc[u] = p * H[u]; cc[vv] = q * H[vv];
                    if (b > 0) {
                        Vec3 in;
                        for (int a = 0; a < 3; a++) in[a] = mclamp(cc[a], -(H[a] - b), H[a] - b);
                        if (mabs(p) < 1) in[u] = cc[u] = msign(p) * (H[u] - b);
                        if (mabs(q) < 1) in[vv] = cc[vv] = msign(q) * (H[vv] - b);
                        Vec3 e = norm(cc - in);
                        id[qi * k + pi] = v(in + e * b, e);
                    } else {
                        n[ax] = s;
                        id[qi * k + pi] = v(cc, n);
                    }
                }
            for (int j = 0; j < k - 1; j++)
                for (int i = 0; i < k - 1; i++) {
                    u32 a = id[j * k + i], B = id[j * k + i + 1], cc = id[(j + 1) * k + i + 1], e = id[(j + 1) * k + i];
                    if (s > 0) quad(a, B, cc, e); else quad(a, e, cc, B);
                }
        }
    return *this;
}

Mesher& Mesher::slab(Vec3 lo, Vec3 hi, f32 bevel) {
    push();
    move((lo + hi) * 0.5f);
    box(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, bevel);
    return pop();
}

Vec3 spline(const std::vector<Vec3>& p, f32 t) {
    int n = (int)p.size();
    if (n == 1) return p[0];
    f32 x = msat(t) * (n - 1);
    int i = mmin((int)x, n - 2);
    f32 f = x - i;
    Vec3 p0 = p[mmax(0, i - 1)], p1 = p[i], p2 = p[i + 1], p3 = p[mmin(n - 1, i + 2)];
    f32 f2 = f * f, f3 = f2 * f;
    return (p1 * 2.0f + (p2 - p0) * f + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * f2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * f3) * 0.5f;
}

Mesher& Mesher::tube(std::vector<Vec3> pts, const std::function<f32(f32)>& radius, const TubeOpt& o) {
    if (o.div > 0 && pts.size() > 1) {
        std::vector<Vec3> q;
        int n = o.div * ((int)pts.size() - 1);
        for (int i = 0; i <= n; i++) q.push_back(spline(pts, i / (f32)n));
        pts.swap(q);
    }
    int n = (int)pts.size();
    if (n < 2) return *this;
    struct Row { Vec3 p, a, b; f32 q; Vec3 t; f32 sl, u; };
    std::vector<Row> rows;
    std::vector<f32> R(n);
    std::vector<Vec3> T(n);
    for (int i = 0; i < n; i++) { R[i] = radius(i / (f32)(n - 1)); T[i] = norm(pts[mmin(n - 1, i + 1)] - pts[mmax(0, i - 1)]); }
    Vec3 nn = len2(o.up) > 0 ? o.up : (mabs(T[0].y) < 0.9f ? Vec3(0, 1, 0) : Vec3(1, 0, 0));
    for (int i = 0; i < n; i++) {
        nn = norm(nn - T[i] * dot(nn, T[i]));
        Vec3 b = cross(T[i], nn);
        f32 d = (i && i < n - 1) ? dist(pts[i + 1], pts[i - 1]) : 0, sl = d > 0 ? (R[i + 1] - R[i - 1]) / d : 0;
        rows.push_back({pts[i], nn, b, R[i], T[i], sl, i / (f32)(n - 1)});
    }
    std::vector<Row> L;
    auto dome = [&](int k, f32 s, int j) {
        static const f32 X[2] = {0.5f, 0.87f}, Q[2] = {0.87f, 0.5f}, S[2] = {0.58f, 1.7f};
        Row r = rows[k];
        r.p = r.p + r.t * (s * r.q * X[j]);
        r.sl = -s * S[j];
        r.q *= Q[j];
        r.u = k ? 1.0f : 0.0f;
        return r;
    };
    if (o.cap == 2) { L.push_back(dome(0, -1, 1)); L.push_back(dome(0, -1, 0)); }
    for (auto& r : rows) L.push_back(r);
    if (o.cap == 2) { L.push_back(dome(n - 1, 1, 0)); L.push_back(dome(n - 1, 1, 1)); }
    int seg = o.seg;
    std::vector<std::vector<u32>> ring(L.size());
    for (size_t r = 0; r < L.size(); r++) {
        const Row& w = L[r];
        for (int i = 0; i < seg; i++) {
            f32 x = (i / (f32)seg) * TAU, cs = mcos(x), sn = msin(x);
            Vec3 d = w.a * cs + w.b * (sn * o.squash);
            Vec3 nm = norm(w.a * (cs * o.squash) + w.b * sn + w.t * (-w.sl));
            ring[r].push_back(v(w.p + d * w.q, nm, 1, o.color ? o.color(w.u, x) : c));
        }
    }
    for (size_t j = 0; j + 1 < ring.size(); j++)
        for (int i = 0; i < seg; i++) { int k = (i + 1) % seg; quad(ring[j][i], ring[j][k], ring[j + 1][k], ring[j + 1][i]); }
    if (o.cap != 0)
        for (int e = 0; e < 2; e++) {
            const Row& w = L[e ? L.size() - 1 : 0];
            f32 s = e ? 1.0f : -1.0f;
            Vec3 op = o.cap == 2 ? w.p + w.t * (s * w.q * 0.27f) : w.p;
            Rgb8 cc = o.color ? o.color((f32)e, 0) : c;
            u32 ctr = v(op, w.t * s, 1, cc);
            std::vector<u32> id = ring[e ? ring.size() - 1 : 0];
            if (o.cap == 1)
                for (auto& vi : id) { Vtx x = out.v[vi]; x.n = nrm(w.t * s); out.v.push_back(x); vi = (u32)out.v.size() - 1; }
            for (int i = 0; i < seg; i++) { int k = (i + 1) % seg; if (e) tri(ctr, id[i], id[k]); else tri(ctr, id[k], id[i]); }
        }
    return *this;
}

Mesher& Mesher::loft(const std::vector<Section>& sec, int seg, int div, bool cap) {
    int ns = (int)sec.size();
    if (ns < 2) return *this;
    auto at = [&](f32 t) {
        f32 x = msat(t) * (ns - 1);
        int i = mmin((int)x, ns - 2);
        f32 f = x - i, f2 = f * f, f3 = f2 * f;
        const Section &p0 = sec[mmax(0, i - 1)], &p1 = sec[i], &p2 = sec[i + 1], &p3 = sec[mmin(ns - 1, i + 2)];
        auto cr = [&](f32 a, f32 b, f32 cc, f32 d) { return 0.5f * (2 * b + (cc - a) * f + (2 * a - 5 * b + 4 * cc - d) * f2 + (3 * b - a - 3 * cc + d) * f3); };
        Section s;
        s.y = cr(p0.y, p1.y, p2.y, p3.y); s.rx = cr(p0.rx, p1.rx, p2.rx, p3.rx); s.rz = cr(p0.rz, p1.rz, p2.rz, p3.rz);
        s.ox = cr(p0.ox, p1.ox, p2.ox, p3.ox); s.oz = cr(p0.oz, p1.oz, p2.oz, p3.oz); s.sq = cr(p0.sq, p1.sq, p2.sq, p3.sq);
        return s;
    };
    auto pw = [](f32 x, f32 e) { return msign(x) * mpow(mabs(x), e); };
    SurfOpt o;
    o.loop = true;
    surf([&](f32 u, f32 w) { Section q = at(w); f32 a = u * TAU, e = 2.0f / mmax(1.0f, q.sq); return Vec3(pw(msin(a), e) * mmax(0.0f, q.rx) + q.ox, q.y, pw(mcos(a), e) * mmax(0.0f, q.rz) + q.oz); }, seg, div * (ns - 1), o);
    if (cap)
        for (int e = 0; e < 2; e++) {
            const Section& q = sec[e ? ns - 1 : 0];
            if (q.rx < 1e-4f) continue;
            f32 s = e ? 1.0f : -1.0f, x = 2.0f / mmax(1.0f, q.sq);
            u32 ctr = v({q.ox, q.y, q.oz}, {0, s, 0});
            std::vector<u32> id;
            for (int i = 0; i < seg; i++) { f32 a = (i / (f32)seg) * TAU; id.push_back(v({pw(msin(a), x) * q.rx + q.ox, q.y, pw(mcos(a), x) * q.rz + q.oz}, {0, s, 0})); }
            for (int i = 0; i < seg; i++) { int k = (i + 1) % seg; if (e) tri(ctr, id[i], id[k]); else tri(ctr, id[k], id[i]); }
        }
    return *this;
}

Mesher& Mesher::rings(const std::vector<std::vector<Vec3>>& rs, bool close, bool cap, f32 hardDeg) {
    if (rs.size() < 2) return *this;
    Mesh t;
    auto pv = [&](Vec3 p) { Vtx x; x.p = p; x.c = c; x.kind = kind; x.rough = rough; x.metal = metal; x.param = param; memcpy(x.j, bj, 4); memcpy(x.w, bw, 4); t.v.push_back(x); t.idx.push_back((u32)t.v.size() - 1); };
    auto tr = [&](Vec3 a, Vec3 b, Vec3 cc) { if (len2(cross(b - a, cc - a)) < 1e-14f) return; pv(a); pv(b); pv(cc); };
    for (size_t r = 0; r + 1 < rs.size(); r++) {
        const auto &r0 = rs[r], &r1 = rs[r + 1];
        int n = (int)r0.size();
        for (int i = 0; i < (close ? n : n - 1); i++) { int j = (i + 1) % n; tr(r0[i], r0[j], r1[j]); tr(r0[i], r1[j], r1[i]); }
    }
    if (cap)
        for (int e = 0; e < 2; e++) {
            const auto& r = e ? rs.back() : rs.front();
            Vec3 ctr;
            for (auto& p : r) ctr += p;
            ctr = ctr / (f32)r.size();
            for (size_t i = 0; i < r.size(); i++) { size_t j = (i + 1) % r.size(); if (e) tr(ctr, r[i], r[j]); else tr(ctr, r[j], r[i]); }
        }
    t.recomputeNormals(hardDeg);
    u32 base = (u32)out.v.size();
    for (Vtx x : t.v) {
        x.p = m.pt(x.p);
        x.n = nrm(x.n);
        if (skin) skin(x.p, x.j, x.w);
        out.v.push_back(x);
    }
    for (size_t i = 0; i + 2 < t.idx.size(); i += 3) tri(base + t.idx[i], base + t.idx[i + 1], base + t.idx[i + 2]);
    return *this;
}

// 耳切法：把簡單多邊形切成三角形
static std::vector<u32> earcut(const std::vector<Vec2>& p) {
    std::vector<u32> id(p.size()), T;
    for (u32 i = 0; i < p.size(); i++) id[i] = i;
    auto cr = [](Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
    int guard = 0;
    while (id.size() > 3 && guard++ < 8000) {
        bool cut = false;
        for (size_t i = 0; i < id.size(); i++) {
            u32 a = id[(i + id.size() - 1) % id.size()], b = id[i], c = id[(i + 1) % id.size()];
            if (cr(p[a], p[b], p[c]) <= 1e-12f) continue;
            bool ok = true;
            for (u32 k : id)
                if (k != a && k != b && k != c && cr(p[a], p[b], p[k]) >= 0 && cr(p[b], p[c], p[k]) >= 0 && cr(p[c], p[a], p[k]) >= 0) { ok = false; break; }
            if (ok) { T.push_back(a); T.push_back(b); T.push_back(c); id.erase(id.begin() + i); cut = true; break; }
        }
        if (!cut) { T.push_back(id[0]); T.push_back(id[1]); T.push_back(id[2]); id.erase(id.begin() + 1); }
    }
    if (id.size() == 3) { T.push_back(id[0]); T.push_back(id[1]); T.push_back(id[2]); }
    return T;
}

Mesher& Mesher::extrude(std::vector<Vec2> poly, f32 d, f32 bev) {
    int n = (int)poly.size();
    if (n < 3) return *this;
    f32 area = 0;
    for (int i = 0; i < n; i++) { Vec2 p = poly[i], q = poly[(i + 1) % n]; area += p.x * q.y - q.x * p.y; }
    if (area < 0) std::reverse(poly.begin(), poly.end());
    struct Nr { Vec3 u, v, m; f32 k; };
    std::vector<Nr> nr(n);
    std::vector<Vec2> ins(n);
    for (int i = 0; i < n; i++) {
        Vec2 p = poly[i], a = poly[(i + n - 1) % n], b = poly[(i + 1) % n];
        Vec3 u = norm(Vec3(p.y - a.y, a.x - p.x, 0)), w = norm(Vec3(b.y - p.y, p.x - b.x, 0)), mm = norm(u + w);
        nr[i] = {u, w, mm, mmax(0.35f, dot(mm, u))};
        ins[i] = Vec2(p.x - mm.x * bev / nr[i].k, p.y - mm.y * bev / nr[i].k);
    }
    std::vector<u32> T = earcut(ins);
    f32 z = d / 2;
    for (int si = 0; si < 2; si++) {
        f32 s = si ? -1.0f : 1.0f;
        std::vector<u32> id(n);
        for (int i = 0; i < n; i++) id[i] = v({ins[i].x, ins[i].y, s * z}, {0, 0, s});
        for (size_t t = 0; t + 2 < T.size(); t += 3) { if (s > 0) tri(id[T[t]], id[T[t + 1]], id[T[t + 2]]); else tri(id[T[t]], id[T[t + 2]], id[T[t + 1]]); }
    }
    auto row = [&](const std::vector<Vec2>& P, f32 zz, f32 tilt) {
        std::vector<u32> r(n * 2);
        for (int i = 0; i < n; i++) {
            bool sharp = dot(nr[i].u, nr[i].v) < 0.75f;
            for (int e = 0; e < 2; e++) {
                Vec3 mm = sharp ? (e ? nr[i].v : nr[i].u) : nr[i].m;
                r[i * 2 + e] = v({P[i].x, P[i].y, zz}, norm(Vec3(mm.x, mm.y, tilt)));
            }
        }
        return r;
    };
    std::vector<std::pair<std::vector<u32>, std::vector<u32>>> strips;
    if (bev > 0) {
        strips.push_back({row(ins, -z, -1), row(poly, -z + bev, -0.4f)});
        strips.push_back({row(poly, -z + bev, 0), row(poly, z - bev, 0)});
        strips.push_back({row(poly, z - bev, 0.4f), row(ins, z, 1)});
    } else strips.push_back({row(poly, -z, 0), row(poly, z, 0)});
    for (auto& s : strips)
        for (int i = 0; i < n; i++) { int k = (i + 1) % n; quad(s.first[i * 2 + 1], s.first[k * 2], s.second[k * 2], s.second[i * 2 + 1]); }
    return *this;
}

Mesher& Mesher::leaf(Vec3 p, Vec3 dir, Vec3 side, f32 length, f32 width, const Vec3* normal, f32 ao, f32 fold) {
    Vec3 mid = p + dir * (length * 0.45f), tip = p + dir * length, up = norm(cross(side, dir));
    Vec3 l = mid + side * (width / 2) + up * (fold * width), r = mid - side * (width / 2) + up * (fold * width), n = normal ? *normal : up;
    u32 a = v(p, n, ao * 0.8f), b = v(l, n, ao), d = v(tip, n, ao), e = v(r, n, ao);
    return quad(a, e, d, b);
}

namespace sd {
f32 ell(Vec3 p, Vec3 c, Vec3 r) {
    Vec3 q((p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z);
    f32 k = len(q), g = len(Vec3(q.x / r.x, q.y / r.y, q.z / r.z));
    return g < 1e-9f ? -mmin(r.x, mmin(r.y, r.z)) : k * (k - 1) / g;
}
f32 cap(Vec3 p, Vec3 a, Vec3 b, f32 ra, f32 rb) {
    Vec3 pa = p - a, d = b - a;
    f32 dd = dot(d, d), t = dd > 1e-12f ? msat(dot(pa, d) / dd) : 0;
    return len(pa - d * t) - (ra + (rb - ra) * t);
}
f32 box(Vec3 p, Vec3 c, Vec3 h, f32 r) {
    f32 x = mabs(p.x - c.x) - h.x + r, y = mabs(p.y - c.y) - h.y + r, z = mabs(p.z - c.z) - h.z + r;
    return len(Vec3(mmax(x, 0.0f), mmax(y, 0.0f), mmax(z, 0.0f))) + mmin(mmax(x, mmax(y, z)), 0.0f) - r;
}
}  // namespace sd

Mesher& Mesher::sdf(const std::function<f32(Vec3)>& f, Vec3 lo, Vec3 hi, f32 step, const SdfOpt& o) {
    int nx = (int)mceil((hi.x - lo.x) / step) + 1, ny = (int)mceil((hi.y - lo.y) / step) + 1, nz = (int)mceil((hi.z - lo.z) / step) + 1;
    const int B = 4;
    f32 half = B * step * 0.87f * 1.35f + step;
    std::vector<f32> D((size_t)nx * ny * nz);
    auto at = [&](int i, int j, int k) { return ((size_t)k * ny + j) * nx + i; };
    auto P = [&](f32 i, f32 j, f32 k) { return Vec3(lo.x + i * step, lo.y + j * step, lo.z + k * step); };
    // 先看每一塊的中心，離表面夠遠的整塊跳過
    for (int k = 0; k < nz; k += B)
        for (int j = 0; j < ny; j += B)
            for (int i = 0; i < nx; i += B) {
                f32 cc = f(P(i + B * 0.5f, j + B * 0.5f, k + B * 0.5f));
                bool far = mabs(cc) > half;
                for (int r = k; r < mmin(nz, k + B); r++)
                    for (int q = j; q < mmin(ny, j + B); q++)
                        for (int p = i; p < mmin(nx, i + B); p++) D[at(p, q, r)] = far ? cc : f(P((f32)p, (f32)q, (f32)r));
            }
    std::vector<i32> id((size_t)nx * ny * nz, -1);
    static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    f32 e = step * 0.6f;
    Rgb8 keepC = c;
    u8 keepM[4] = {kind, rough, metal, param};
    for (int k = 0; k < nz - 1; k++)
        for (int j = 0; j < ny - 1; j++)
            for (int i = 0; i < nx - 1; i++) {
                size_t oo = at(i, j, k);
                f32 d[8] = {D[oo], D[oo + 1], D[oo + nx], D[oo + nx + 1], D[oo + (size_t)nx * ny], D[oo + (size_t)nx * ny + 1], D[oo + (size_t)nx * ny + nx], D[oo + (size_t)nx * ny + nx + 1]};
                int mask = 0;
                for (int q = 0; q < 8; q++) if (d[q] < 0) mask |= 1 << q;
                if (!mask || mask == 255) continue;
                f32 x = 0, y = 0, z = 0;
                int n = 0;
                for (auto& ed : E) {
                    int a = ed[0], b = ed[1];
                    if ((d[a] < 0) == (d[b] < 0)) continue;
                    f32 t = d[a] / (d[a] - d[b]);
                    x += (a & 1) + ((b & 1) - (a & 1)) * t; y += ((a >> 1) & 1) + (((b >> 1) & 1) - ((a >> 1) & 1)) * t; z += (a >> 2) + ((b >> 2) - (a >> 2)) * t;
                    n++;
                }
                Vec3 p = P(i + x / n, j + y / n, k + z / n);
                auto grad = [&](Vec3 q) { return norm(Vec3(f(q + Vec3(e, 0, 0)) - f(q - Vec3(e, 0, 0)), f(q + Vec3(0, e, 0)) - f(q - Vec3(0, e, 0)), f(q + Vec3(0, 0, e)) - f(q - Vec3(0, 0, e)))); };
                Vec3 g = grad(p);
                p = p - g * f(p);            // 貼回真正的表面
                g = grad(p);
                f32 oc = 0;
                if (o.ao > 0) {
                    static const f32 HW[3][2] = {{1.5f, 0.5f}, {4, 0.35f}, {9, 0.22f}};
                    for (auto& hw : HW) { f32 h = step * hw[0]; oc += mmax(0.0f, 1 - f(p + g * h) / h) * hw[1]; }
                }
                if (o.material) o.material(p, g, *this);
                id[oo] = (i32)v(p, g, mclamp(1 - oc * o.ao, 0.12f, 1.0f), o.color ? o.color(p, g) : c);
            }
    c = keepC; kind = keepM[0]; rough = keepM[1]; metal = keepM[2]; param = keepM[3];
    auto Q = [&](i32 a, i32 b, i32 cc, i32 dd, bool s) { if (a < 0 || b < 0 || cc < 0 || dd < 0) return; if (s) quad(a, b, cc, dd); else quad(a, dd, cc, b); };
    size_t sx = 1, sy = nx, sz = (size_t)nx * ny;
    for (int k = 1; k < nz - 1; k++)
        for (int j = 1; j < ny - 1; j++)
            for (int i = 1; i < nx - 1; i++) {
                size_t oo = at(i, j, k);
                bool a = D[oo] < 0;
                if (a != (D[oo + sx] < 0)) Q(id[oo - sy - sz], id[oo - sz], id[oo], id[oo - sy], a);
                if (a != (D[oo + sy] < 0)) Q(id[oo - sx - sz], id[oo - sx], id[oo], id[oo - sz], a);
                if (a != (D[oo + sz] < 0)) Q(id[oo - sx - sy], id[oo - sy], id[oo], id[oo - sx], a);
            }
    return *this;
}

std::vector<Vec2> gearProfile(int teeth, f32 radius, f32 depth, f32 width) {
    std::vector<Vec2> p;
    f32 A[5] = {0, 0.5f - width * 0.62f, 0.5f - width * 0.36f, 0.5f + width * 0.36f, 0.5f + width * 0.62f};
    f32 Q[5] = {radius - depth, radius - depth, radius, radius, radius - depth};
    for (int i = 0; i < teeth; i++)
        for (int k = 0; k < 5; k++) { f32 t = ((i + A[k]) / teeth) * TAU; p.push_back({mcos(t) * Q[k], msin(t) * Q[k]}); }
    return p;
}

}  // namespace mo
