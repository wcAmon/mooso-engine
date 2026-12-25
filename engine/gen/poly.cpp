#include "poly.h"

#include "../core/noise.h"

#include <algorithm>
#include <unordered_map>

#if !defined(__wasm__) && !defined(__EMSCRIPTEN__)
#include <thread>
#define MO_THREADS 1
#endif

namespace mo {

PSkin PSkinAcc::get() const {
    PSkin s;
    int idx[4] = {0, 0, 0, 0};
    f32 val[4] = {0, 0, 0, 0};
    for (int b = 0; b < B_COUNT; b++) {
        f32 x = w[b];
        if (x <= 0) continue;
        for (int k = 0; k < 4; k++) if (x > val[k]) { for (int q = 3; q > k; q--) { val[q] = val[q - 1]; idx[q] = idx[q - 1]; } val[k] = x; idx[k] = b; break; }
    }
    f32 sum = val[0] + val[1] + val[2] + val[3];
    if (sum <= 0) return s;
    for (int k = 0; k < 4; k++) { s.j[k] = (u8)idx[k]; s.w[k] = val[k] / sum; if (s.w[k] < 0.004f) { s.w[k] = 0; s.j[k] = 0; } }
    f32 t = s.w[0] + s.w[1] + s.w[2] + s.w[3];
    for (int k = 0; k < 4; k++) s.w[k] /= t;
    return s;
}
PSkin skinLerp(const PSkin& a, const PSkin& b, f32 t) {
    PSkinAcc acc;
    acc.add(a, 1 - t);
    acc.add(b, t);
    return acc.get();
}

void PolyMesh::append(const PolyMesh& o) {
    u32 v0 = (u32)v.size(), f0 = (u32)f.size();
    u16 m0 = (u16)mats.size();
    v.insert(v.end(), o.v.begin(), o.v.end());
    mats.insert(mats.end(), o.mats.begin(), o.mats.end());
    for (PFace q : o.f) { for (int k = 0; k < q.n; k++) q.v[k] += v0; q.mat += m0; q.root += f0; f.push_back(q); }
    for (auto c : o.creases) creases.push_back({c.a + v0, c.b + v0, c.s});
}
void PolyMesh::flip() {
    for (auto& q : f) { if (q.n == 4) std::swap(q.v[1], q.v[3]); else std::swap(q.v[1], q.v[2]); }
}
void PolyMesh::transform(const Mat4& m) {
    for (auto& x : v) { Vec3 p = x.p; x.p = {m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12], m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13], m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]}; }
}
u32 PolyMesh::rings(const std::vector<std::vector<Vec3>>& rs, const PSkin& s, u16 m, bool loop, bool capA, bool capB) {
    u32 base = (u32)v.size();
    if (rs.empty()) return base;
    u32 n = (u32)rs[0].size();
    for (auto& r : rs) for (auto& p : r) vert(p, s);
    for (size_t k = 0; k + 1 < rs.size(); k++) {
        u32 a = base + (u32)k * n, b = a + n;
        for (u32 i = 0; i < (loop ? n : n - 1); i++) { u32 j = (i + 1) % n; quad(a + i, a + j, b + j, b + i, m); }
    }
    for (int cap = 0; cap < 2; cap++) {
        if (!(cap ? capB : capA)) continue;
        const auto& r = cap ? rs.back() : rs[0];
        u32 a = base + (cap ? (u32)(rs.size() - 1) * n : 0);
        Vec3 c(0);
        for (auto& p : r) c = c + p;
        u32 ci = vert(c * (1.0f / n), s);
        for (u32 i = 0; i < n; i++) { u32 j = (i + 1) % n; if (cap) tri(ci, a + i, a + j, m); else tri(ci, a + j, a + i, m); }
    }
    return base;
}

namespace {
inline u64 ekey(u32 a, u32 b) { return a < b ? ((u64)a << 32) | b : ((u64)b << 32) | a; }
struct Edge { u32 a, b; i32 f0 = -1, f1 = -1; f32 s = 0; };
struct Topo {
    std::vector<Edge> e;
    std::unordered_map<u64, u32> map;
    std::vector<u32> fe;      // 每個面的每條邊：f*4 + k
    void build(const PolyMesh& m) {
        map.reserve(m.f.size() * 3);
        fe.assign(m.f.size() * 4, 0);
        for (size_t fi = 0; fi < m.f.size(); fi++) {
            const PFace& q = m.f[fi];
            for (int k = 0; k < q.n; k++) {
                u32 a = q.v[k], b = q.v[(k + 1) % q.n];
                u64 key = ekey(a, b);
                auto it = map.find(key);
                u32 ei;
                if (it == map.end()) { ei = (u32)e.size(); map.emplace(key, ei); Edge ed; ed.a = a; ed.b = b; ed.f0 = (i32)fi; e.push_back(ed); }
                else { ei = it->second; if (e[ei].f1 < 0) e[ei].f1 = (i32)fi; }
                fe[fi * 4 + k] = ei;
            }
        }
        for (auto& c : m.creases) { auto it = map.find(ekey(c.a, c.b)); if (it != map.end()) e[it->second].s = mmax(e[it->second].s, c.s); }
    }
};
Vec3 faceNormal(const PolyMesh& m, const PFace& q) {
    if (q.n == 4) return cross(m.v[q.v[2]].p - m.v[q.v[0]].p, m.v[q.v[3]].p - m.v[q.v[1]].p);
    return cross(m.v[q.v[1]].p - m.v[q.v[0]].p, m.v[q.v[2]].p - m.v[q.v[0]].p);
}
}  // namespace

void PolyMesh::subdivide(int levels) {
    for (int lv = 0; lv < levels; lv++) {
        Topo T;
        T.build(*this);
        u32 nv = (u32)v.size(), ne = (u32)T.e.size(), nf = (u32)f.size();
        std::vector<PVert> out(nv + ne + nf);
        // 面點
        for (u32 fi = 0; fi < nf; fi++) {
            const PFace& q = f[fi];
            PVert x;
            PSkinAcc acc;
            Vec3 p(0);
            f32 ao = 0, tint = 0, k = 1.0f / q.n;
            f32 pa = 0, pb = 0;
            for (int i = 0; i < q.n; i++) { const PVert& a = v[q.v[i]]; p = p + a.p; acc.add(a.s, k); ao += a.ao; tint += a.tint; pa += a.a; pb += a.b; }
            x.p = p * k; x.s = acc.get(); x.ao = ao * k; x.tint = tint * k; x.a = pa * k; x.b = pb * k;
            out[nv + ne + fi] = x;
        }
        // 邊點
        for (u32 ei = 0; ei < ne; ei++) {
            const Edge& ed = T.e[ei];
            const PVert &a = v[ed.a], &b = v[ed.b];
            PVert x;
            Vec3 mid = (a.p + b.p) * 0.5f;
            f32 sh = ed.f1 < 0 ? 9.0f : ed.s;
            x.ao = (a.ao + b.ao) * 0.5f; x.tint = (a.tint + b.tint) * 0.5f; x.a = (a.a + b.a) * 0.5f; x.b = (a.b + b.b) * 0.5f;
            if (sh >= 1) { x.p = mid; x.s = skinLerp(a.s, b.s, 0.5f); }
            else {
                const PVert &f0 = out[nv + ne + ed.f0], &f1 = out[nv + ne + ed.f1];
                Vec3 sm = (a.p + b.p + f0.p + f1.p) * 0.25f;
                x.p = lerp(sm, mid, sh);
                PSkinAcc acc;
                f32 kf = 0.25f * (1 - sh), kv = 0.5f - kf;
                acc.add(a.s, kv); acc.add(b.s, kv); acc.add(f0.s, kf); acc.add(f1.s, kf);
                x.s = acc.get();
            }
            out[nv + ei] = x;
        }
        // 原本的頂點
        struct VInfo { f32 n = 0, nfc = 0; Vec3 F{0, 0, 0}, O{0, 0, 0}; int sharp = 0; u32 sa = 0, sb = 0; f32 smin = 9; };
        std::vector<VInfo> vi(nv);
        for (u32 ei = 0; ei < ne; ei++) {
            const Edge& ed = T.e[ei];
            f32 sh = ed.f1 < 0 ? 9.0f : ed.s;
            for (int side = 0; side < 2; side++) {
                u32 me = side ? ed.b : ed.a, other = side ? ed.a : ed.b;
                VInfo& x = vi[me];
                x.n += 1; x.O = x.O + v[other].p;
                if (sh > 0) { if (x.sharp == 0) x.sa = other; else if (x.sharp == 1) x.sb = other; x.sharp++; x.smin = mmin(x.smin, sh); }
            }
        }
        for (u32 fi = 0; fi < nf; fi++) { const PFace& q = f[fi]; for (int i = 0; i < q.n; i++) { VInfo& x = vi[q.v[i]]; x.nfc += 1; x.F = x.F + out[nv + ne + fi].p; } }
        // 蒙皮權重照同樣的比例混合：先收集每個頂點鄰居的貢獻
        std::vector<PSkinAcc> sacc(nv);
        for (u32 i = 0; i < nv; i++) {
            const VInfo& x = vi[i];
            const PVert& a = v[i];
            PVert o = a;
            if (x.n < 1 || x.nfc < 1) { out[i] = o; continue; }
            Vec3 smooth = x.F * (1.0f / (x.nfc * x.n)) + a.p * ((x.n - 2) / x.n) + x.O * (1.0f / (x.n * x.n));
            if (x.sharp >= 3) o.p = a.p;
            else if (x.sharp == 2) {
                Vec3 cr = a.p * 0.75f + (v[x.sa].p + v[x.sb].p) * 0.125f;
                o.p = x.smin >= 1 ? cr : lerp(smooth, cr, x.smin);
            } else o.p = smooth;
            out[i] = o;
        }
        // 權重：平滑的頂點取周圍的平均（和位置同樣的係數），摺邊與角落維持原樣
        for (u32 ei = 0; ei < ne; ei++) {
            const Edge& ed = T.e[ei];
            for (int side = 0; side < 2; side++) {
                u32 me = side ? ed.b : ed.a, other = side ? ed.a : ed.b;
                const VInfo& x = vi[me];
                if (x.sharp >= 2 || x.n < 1) continue;
                sacc[me].add(v[other].s, 1.0f / (x.n * x.n));
            }
        }
        for (u32 fi = 0; fi < nf; fi++) {
            const PFace& q = f[fi];
            for (int i = 0; i < q.n; i++) { const VInfo& x = vi[q.v[i]]; if (x.sharp >= 2 || x.n < 1) continue; sacc[q.v[i]].add(out[nv + ne + fi].s, 1.0f / (x.nfc * x.n)); }
        }
        for (u32 i = 0; i < nv; i++) {
            const VInfo& x = vi[i];
            if (x.sharp >= 2 || x.n < 1 || x.nfc < 1) continue;
            sacc[i].add(v[i].s, (x.n - 2) / x.n);
            out[i].s = sacc[i].get();
        }
        for (u32 i = nv; i < nv + ne + nf; i++) out[i].src = -1;
        // 新的面
        std::vector<PFace> nfaces;
        nfaces.reserve(nf * 4);
        for (u32 fi = 0; fi < nf; fi++) {
            const PFace& q = f[fi];
            for (int i = 0; i < q.n; i++) {
                PFace c;
                c.n = 4; c.mat = q.mat; c.root = q.root; c.hidden = q.hidden;
                c.v[0] = q.v[i];
                c.v[1] = nv + T.fe[fi * 4 + i];
                c.v[2] = nv + ne + fi;
                c.v[3] = nv + T.fe[fi * 4 + (i + q.n - 1) % q.n];
                nfaces.push_back(c);
            }
        }
        std::vector<Crease> nc;
        for (u32 ei = 0; ei < ne; ei++) {
            const Edge& ed = T.e[ei];
            if (ed.s <= 0) continue;
            f32 s2 = ed.s >= 9 ? ed.s : ed.s - 1;
            if (s2 <= 0) continue;
            nc.push_back({ed.a, nv + ei, s2});
            nc.push_back({nv + ei, ed.b, s2});
        }
        v.swap(out);
        f.swap(nfaces);
        creases.swap(nc);
    }
}

void PolyMesh::vertexNormals(std::vector<Vec3>& n) const {
    n.assign(v.size(), Vec3(0));
    for (auto& q : f) { Vec3 fn = faceNormal(*this, q); for (int k = 0; k < q.n; k++) n[q.v[k]] = n[q.v[k]] + fn; }
    for (auto& x : n) x = len2(x) > 1e-20f ? norm(x) : Vec3(0, 1, 0);
}

void PolyMesh::displace(const std::function<f32(const PVert&, Vec3 n)>& fn) {
    std::vector<Vec3> n;
    vertexNormals(n);
    for (size_t i = 0; i < v.size(); i++) v[i].p = v[i].p + n[i] * fn(v[i], n[i]);
}

void PolyMesh::smooth(int iters, f32 k) {
    Topo T;
    T.build(*this);
    std::vector<u8> fixed(v.size(), 0);
    for (auto& e : T.e) if (e.f1 < 0 || e.s > 0) fixed[e.a] = fixed[e.b] = 1;
    for (int it = 0; it < iters; it++) {
        std::vector<Vec3> sum(v.size(), Vec3(0));
        std::vector<f32> cnt(v.size(), 0);
        for (auto& e : T.e) { sum[e.a] = sum[e.a] + v[e.b].p; sum[e.b] = sum[e.b] + v[e.a].p; cnt[e.a] += 1; cnt[e.b] += 1; }
        for (size_t i = 0; i < v.size(); i++) if (!fixed[i] && cnt[i] > 0) v[i].p = lerp(v[i].p, sum[i] * (1 / cnt[i]), k);
    }
}

void PolyMesh::solidify(f32 thick, u16 innerMat) {
    std::vector<Vec3> n;
    vertexNormals(n);
    Topo T;
    T.build(*this);
    u32 nv = (u32)v.size();
    size_t nf = f.size();
    for (u32 i = 0; i < nv; i++) { PVert x = v[i]; x.p = x.p - n[i] * thick; x.ao *= 0.7f; v.push_back(x); }
    for (size_t i = 0; i < nf; i++) {
        PFace q = f[i];
        for (int k = 0; k < q.n; k++) q.v[k] += nv;
        if (q.n == 4) std::swap(q.v[1], q.v[3]); else std::swap(q.v[1], q.v[2]);
        if (innerMat != 0xffff) q.mat = innerMat;
        f.push_back(q);
    }
    for (auto& e : T.e) {
        if (e.f1 >= 0) continue;
        // 邊界邊在它那個面裡的方向是 a→b；邊緣的面要接成朝外
        const PFace& q = f[e.f0];
        bool fwd = false;
        for (int k = 0; k < q.n; k++) if (q.v[k] == e.a && q.v[(k + 1) % q.n] == e.b) fwd = true;
        u32 a = fwd ? e.a : e.b, b = fwd ? e.b : e.a;
        PFace r;
        r.n = 4; r.mat = q.mat; r.root = q.root;
        r.v[0] = b; r.v[1] = a; r.v[2] = a + nv; r.v[3] = b + nv;
        f.push_back(r);
        creases.push_back({a, b, 2});
    }
}

void PolyMesh::toMesh(Mesh& out) const {
    Topo T;
    T.build(*this);
    size_t nf = f.size();
    std::vector<Vec3> fn(nf);
    std::vector<f32> farea(nf);
    for (size_t i = 0; i < nf; i++) { Vec3 x = faceNormal(*this, f[i]); fn[i] = len2(x) > 1e-24f ? norm(x) : Vec3(0, 1, 0); farea[i] = len(x) * 0.5f; }
    // 並查集：同一個頂點周圍、中間沒有銳利邊隔開的面共用一條法線
    std::vector<u32> par(nf * 4);
    for (u32 i = 0; i < par.size(); i++) par[i] = i;
    auto find = [&](u32 x) { while (par[x] != x) { par[x] = par[par[x]]; x = par[x]; } return x; };
    auto corner = [&](i32 fi, u32 vert) { const PFace& q = f[fi]; for (int k = 0; k < q.n; k++) if (q.v[k] == vert) return (u32)fi * 4 + k; return (u32)fi * 4; };
    for (auto& e : T.e) {
        if (e.f1 < 0 || e.s > 0) continue;
        f32 hard = mmin(mats[f[e.f0].mat].hard, mats[f[e.f1].mat].hard);
        if (hard < 179.5f && dot(fn[e.f0], fn[e.f1]) < mcos(hard * DEG)) continue;
        u32 a0 = find(corner(e.f0, e.a)), a1 = find(corner(e.f1, e.a));
        if (a0 != a1) par[a0] = a1;
        u32 b0 = find(corner(e.f0, e.b)), b1 = find(corner(e.f1, e.b));
        if (b0 != b1) par[b0] = b1;
    }
    std::vector<Vec3> cn(nf * 4, Vec3(0));
    for (size_t fi = 0; fi < nf; fi++) {
        const PFace& q = f[fi];
        for (int k = 0; k < q.n; k++) {
            Vec3 p = v[q.v[k]].p, a = v[q.v[(k + 1) % q.n]].p - p, b = v[q.v[(k + q.n - 1) % q.n]].p - p;
            f32 la = len(a), lb = len(b);
            f32 ang = la > 1e-9f && lb > 1e-9f ? macos(dot(a, b) / (la * lb)) : 0;
            if (normalWeight > 0) ang *= mpow(mmax(farea[fi], 1e-12f), normalWeight);
            u32 r = find((u32)fi * 4 + k);
            cn[r] = cn[r] + fn[fi] * ang;
        }
    }
    std::unordered_map<u64, u32> vmap;
    vmap.reserve(nf * 2);
    auto emit = [&](size_t fi, int k, bool back) {
        const PFace& q = f[fi];
        u32 r = find((u32)fi * 4 + k);
        u64 key = ((u64)r << 20) ^ ((u64)q.mat << 1) ^ (back ? 1 : 0) ^ ((u64)q.v[k] << 40);
        auto it = vmap.find(key);
        if (it != vmap.end()) return it->second;
        const PVert& s = v[q.v[k]];
        const PMat& m = mats[q.mat];
        Vtx x;
        x.p = s.p;
        Vec3 n = len2(cn[r]) > 1e-20f ? norm(cn[r]) : fn[fi];
        x.n = back ? n * -1.0f : n;
        f32 t = s.tint;
        x.c = {(u8)mclamp(m.c.r * t, 0.0f, 255.0f), (u8)mclamp(m.c.g * t, 0.0f, 255.0f), (u8)mclamp(m.c.b * t, 0.0f, 255.0f)};
        x.ao = (u8)(msat(s.ao * m.aoScale * (back ? 0.75f : 1.0f)) * 255);
        x.kind = m.kind; x.rough = m.rough; x.metal = m.metal; x.param = m.param;
        int tot = 0;
        for (int i = 0; i < 4; i++) { x.j[i] = s.s.j[i]; int w8 = (int)(s.s.w[i] * 255 + 0.5f); x.w[i] = (u8)w8; tot += w8; }
        x.w[0] = (u8)mclamp((int)x.w[0] + 255 - tot, 0, 255);
        for (int i = 1; i < 4; i++) if (!x.w[i]) x.j[i] = 0;
        u32 id = (u32)out.v.size();
        out.v.push_back(x);
        vmap.emplace(key, id);
        return id;
    };
    for (size_t fi = 0; fi < nf; fi++) {
        const PFace& q = f[fi];
        if (q.hidden) continue;
        bool two = mats[q.mat].twoSided;
        for (int back = 0; back < (two ? 2 : 1); back++) {
            u32 id[4];
            for (int k = 0; k < q.n; k++) id[k] = emit(fi, k, back != 0);
            auto tri = [&](u32 a, u32 b, u32 c) { out.idx.push_back(a); if (back) { out.idx.push_back(c); out.idx.push_back(b); } else { out.idx.push_back(b); out.idx.push_back(c); } };
            if (q.n == 3) tri(id[0], id[1], id[2]);
            else if (len2(v[q.v[0]].p - v[q.v[2]].p) <= len2(v[q.v[1]].p - v[q.v[3]].p)) { tri(id[0], id[1], id[2]); tri(id[0], id[2], id[3]); }
            else { tri(id[0], id[1], id[3]); tri(id[1], id[2], id[3]); }
        }
    }
}

void PolyMesh::compact() {
    std::vector<u32> map(v.size(), 0xffffffffU);
    std::vector<PVert> nv;
    for (auto& q : f) for (int k = 0; k < q.n; k++) {
        u32& m = map[q.v[k]];
        if (m == 0xffffffffU) { m = (u32)nv.size(); nv.push_back(v[q.v[k]]); }
        q.v[k] = m;
    }
    std::vector<Crease> nc;
    for (auto& c : creases) if (map[c.a] != 0xffffffffU && map[c.b] != 0xffffffffU) nc.push_back({map[c.a], map[c.b], c.s});
    v.swap(nv); creases.swap(nc);
}

void PolyMesh::creaseByAngle(f32 angleDeg, f32 sharp) {
    Topo T;
    T.build(*this);
    const f32 cs = mcos(angleDeg * DEG);
    for (auto& e : T.e) {
        if (e.f1 < 0) continue;
        Vec3 a = faceNormal(*this, f[e.f0]), b = faceNormal(*this, f[e.f1]);
        if (dot(norm(a), norm(b)) < cs) crease(e.a, e.b, sharp);
    }
}

void PolyMesh::bevel(f32 width, f32 angleDeg) {
    if (width <= 0 || f.empty()) return;
    Topo T;
    T.build(*this);
    const size_t nf = f.size(), nv0 = v.size();
    std::vector<Vec3> fn(nf);
    for (size_t i = 0; i < nf; i++) fn[i] = norm(faceNormal(*this, f[i]));
    const f32 cs = mcos(angleDeg * DEG);
    std::vector<u8> sharp(T.e.size(), 0), ns(nv0, 0);
    for (size_t i = 0; i < T.e.size(); i++) {
        const Edge& e = T.e[i];
        if (e.f1 < 0 || dot(fn[e.f0], fn[e.f1]) >= cs) continue;
        sharp[i] = 1;
        if (ns[e.a] < 250) ns[e.a]++;
        if (ns[e.b] < 250) ns[e.b]++;
    }
    auto cornerOf = [&](i32 fi, u32 vert) { const PFace& q = f[fi]; for (int k = 0; k < q.n; k++) if (q.v[k] == vert) return k; return 0; };
    auto across = [&](i32 fi, u32 ei) { const Edge& e = T.e[ei]; return e.f0 == fi ? e.f1 : e.f0; };
    auto nextEdge = [&](i32 fi, int k) { return T.fe[(size_t)fi * 4 + k]; };
    auto prevEdge = [&](i32 fi, int k) { return T.fe[(size_t)fi * 4 + (k + f[fi].n - 1) % f[fi].n]; };
    auto dirOf = [&](u32 ei, u32 from) { const Edge& e = T.e[ei]; return v[e.a == from ? e.b : e.a].p - v[from].p; };
    std::vector<u32> cv(nf * 4, 0xffffffffU);
    for (size_t fi = 0; fi < nf; fi++) for (int k = 0; k < f[fi].n; k++) {
        if (cv[fi * 4 + k] != 0xffffffffU) continue;
        u32 vert = f[fi].v[k];
        if (ns[vert] < 2) { cv[fi * 4 + k] = vert; continue; }
        // 這個角屬於哪一片「扇」：繞著頂點、中間沒有銳利邊隔開的一串面。先順時針倒回扇的開頭
        i32 cur = (i32)fi;
        for (int guard = 0; guard < 64; guard++) {
            u32 e = nextEdge(cur, cornerOf(cur, vert));
            i32 g = across(cur, e);
            if (sharp[e] || g < 0 || g == (i32)fi) break;
            cur = g;
        }
        // 再逆時針走到扇的結尾，沿路收集邊的方向
        std::vector<i32> fan;
        u32 e1 = nextEdge(cur, cornerOf(cur, vert)), e2 = e1;
        Vec3 sum(0);
        f32 minLen = 1e9f;
        {
            Vec3 d = dirOf(e1, vert);
            minLen = mmin(minLen, len(d));
            sum = sum + norm(d);
        }
        for (int guard = 0; guard < 64; guard++) {
            fan.push_back(cur);
            e2 = prevEdge(cur, cornerOf(cur, vert));
            Vec3 d = dirOf(e2, vert);
            minLen = mmin(minLen, len(d));
            sum = sum + norm(d);
            i32 g = across(cur, e2);
            if (sharp[e2] || g < 0 || g == fan[0]) break;
            cur = g;
        }
        Vec3 d1 = norm(dirOf(e1, vert)), d2 = norm(dirOf(e2, vert));
        bool s1 = sharp[e1], s2 = sharp[e2];
        Vec3 u = len2(sum) > 1e-8f ? norm(sum) : norm(d1 + d2);
        if (s1 && !s2) u = d2;                        // 一邊是開口：沿著開口的邊滑
        if (s2 && !s1) u = d1;
        f32 t = 0;
        if (s1) t = mmax(t, width / mmax(len(cross(u, d1)), 0.25f));
        if (s2) t = mmax(t, width / mmax(len(cross(u, d2)), 0.25f));
        t = mmin(t, minLen * 0.45f);
        u32 id = vert;
        if (t > 0) { PVert x = v[vert]; x.p = x.p + u * t; id = (u32)v.size(); v.push_back(x); }
        for (i32 g : fan) cv[(size_t)g * 4 + cornerOf(g, vert)] = id;
    }
    std::vector<PFace> out;
    out.reserve(nf * 2);
    for (size_t fi = 0; fi < nf; fi++) {
        PFace q = f[fi];
        for (int k = 0; k < q.n; k++) q.v[k] = cv[fi * 4 + k];
        out.push_back(q);
    }
    auto add = [&](std::initializer_list<u32> ids, u16 m) {
        u32 p[8]; int n = 0;
        for (u32 x : ids) { if (n && (p[n - 1] == x)) continue; p[n++] = x; }
        if (n > 1 && p[0] == p[n - 1]) n--;
        if (n < 3) return;
        PFace q; q.mat = m; q.root = (u32)out.size();
        if (n == 3) { q.n = 3; q.v[0] = p[0]; q.v[1] = p[1]; q.v[2] = p[2]; out.push_back(q); }
        else { q.n = 4; q.v[0] = p[0]; q.v[1] = p[1]; q.v[2] = p[2]; q.v[3] = p[3]; out.push_back(q); }
    };
    for (size_t i = 0; i < T.e.size(); i++) {         // 每條銳利邊補一條倒角面
        if (!sharp[i]) continue;
        const Edge& e = T.e[i];
        i32 A = e.f0, B = e.f1;
        if (f[A].v[(cornerOf(A, e.a) + 1) % f[A].n] != e.b) std::swap(A, B);      // A 是照 a→b 走的那一面
        u32 Aa = cv[(size_t)A * 4 + cornerOf(A, e.a)], Ab = cv[(size_t)A * 4 + cornerOf(A, e.b)];
        u32 Ba = cv[(size_t)B * 4 + cornerOf(B, e.a)], Bb = cv[(size_t)B * 4 + cornerOf(B, e.b)];
        add({Ab, Aa, Ba, Bb}, f[A].mat);
    }
    std::vector<i32> anyFace(nv0, -1);
    for (size_t fi = 0; fi < nf; fi++) for (int k = 0; k < f[fi].n; k++) if (anyFace[f[fi].v[k]] < 0) anyFace[f[fi].v[k]] = (i32)fi;
    for (u32 vert = 0; vert < nv0; vert++) {          // 三條以上銳利邊交會的角：補一塊多邊形
        if (ns[vert] < 3) continue;
        i32 start = anyFace[vert];
        if (start < 0) continue;
        std::vector<u32> ring;
        i32 cur = start;
        bool closed = false;
        for (int guard = 0; guard < 64; guard++) {
            u32 id = cv[(size_t)cur * 4 + cornerOf(cur, vert)];
            if (ring.empty() || ring.back() != id) ring.push_back(id);
            i32 g = across(cur, prevEdge(cur, cornerOf(cur, vert)));
            if (g < 0) break;
            if (g == start) { closed = true; break; }
            cur = g;
        }
        if (!closed) continue;
        if (ring.size() > 1 && ring.front() == ring.back()) ring.pop_back();
        if (ring.size() < 3) continue;
        u16 m = f[start].mat;
        if (ring.size() == 3) add({ring[0], ring[1], ring[2]}, m);
        else if (ring.size() == 4) add({ring[0], ring[1], ring[2], ring[3]}, m);
        else for (size_t k = 1; k + 1 < ring.size(); k++) add({ring[0], ring[k], ring[k + 1]}, m);
    }
    f.swap(out);
    creases.clear();
    compact();
}

// ── 基本形狀 ──
u32 PolyMesh::box(Vec3 lo, Vec3 hi, u16 m, int sx, int sy, int sz) {
    u32 base = (u32)v.size();
    sx = mmax(sx, 1); sy = mmax(sy, 1); sz = mmax(sz, 1);
    const int n[3] = {sx, sy, sz};
    std::vector<u32> id((size_t)(sx + 1) * (sy + 1) * (sz + 1), 0xffffffffU);
    PSkin sk;
    auto at = [&](int i, int j, int k) -> u32 {
        u32& x = id[((size_t)k * (sy + 1) + j) * (sx + 1) + i];
        if (x == 0xffffffffU) x = vert({mlerp(lo.x, hi.x, (f32)i / sx), mlerp(lo.y, hi.y, (f32)j / sy), mlerp(lo.z, hi.z, (f32)k / sz)}, sk);
        return x;
    };
    for (int ax = 0; ax < 3; ax++) for (int side = 0; side < 2; side++) {
        int u = (ax + 1) % 3, w = (ax + 2) % 3;
        for (int a = 0; a < n[u]; a++) for (int b = 0; b < n[w]; b++) {
            int c[4][3];
            const int du[4] = {0, 1, 1, 0}, dw[4] = {0, 0, 1, 1};
            for (int q = 0; q < 4; q++) { c[q][ax] = side ? n[ax] : 0; c[q][u] = a + du[q]; c[q][w] = b + dw[q]; }
            u32 q0 = at(c[0][0], c[0][1], c[0][2]), q1 = at(c[1][0], c[1][1], c[1][2]), q2 = at(c[2][0], c[2][1], c[2][2]), q3 = at(c[3][0], c[3][1], c[3][2]);
            // (u, w, ax) 是右手系，所以 u→w 的繞法朝 +ax
            if (side) quad(q0, q1, q2, q3, m); else quad(q0, q3, q2, q1, m);
        }
    }
    return base;
}
u32 PolyMesh::sphere(Vec3 c, Vec3 r, int seg, u16 m) {
    u32 base = box(Vec3(-1), Vec3(1), m, seg, seg, seg);
    for (size_t i = base; i < v.size(); i++) {
        Vec3 p = v[i].p, q(p.x * p.x, p.y * p.y, p.z * p.z);
        // 方塊→球的等面積對應（比直接正規化均勻）
        Vec3 s(p.x * msqrt(mmax(1 - q.y * 0.5f - q.z * 0.5f + q.y * q.z / 3, 0.0f)), p.y * msqrt(mmax(1 - q.z * 0.5f - q.x * 0.5f + q.z * q.x / 3, 0.0f)), p.z * msqrt(mmax(1 - q.x * 0.5f - q.y * 0.5f + q.x * q.y / 3, 0.0f)));
        v[i].p = c + Vec3(s.x * r.x, s.y * r.y, s.z * r.z);
    }
    return base;
}
u32 PolyMesh::lathe(const std::vector<Vec2>& pr, int seg, u16 m) {
    u32 base = (u32)v.size();
    seg = mmax(seg, 3);
    PSkin sk;
    std::vector<u32> first(pr.size());
    std::vector<u8> pole(pr.size());
    for (size_t i = 0; i < pr.size(); i++) {
        pole[i] = pr[i].x <= 1e-6f;
        first[i] = (u32)v.size();
        if (pole[i]) vert({0, pr[i].y, 0}, sk);
        else for (int k = 0; k < seg; k++) { f32 a = k * TAU / seg; vert({pr[i].x * msin(a), pr[i].y, pr[i].x * mcos(a)}, sk); }
    }
    for (size_t i = 0; i + 1 < pr.size(); i++) {
        u32 a = first[i], b = first[i + 1];
        if (pole[i] && pole[i + 1]) continue;
        for (int k = 0; k < seg; k++) {
            int j = (k + 1) % seg;
            if (pole[i]) tri(a, b + j, b + k, m);
            else if (pole[i + 1]) tri(a + k, a + j, b, m);
            else quad(a + k, a + j, b + j, b + k, m);
        }
    }
    return base;
}
namespace {
f32 cross2(Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
// 耳切法：把簡單多邊形（逆時針）切成三角形
void earClip(const std::vector<Vec2>& p, std::vector<u32>& tris) {
    std::vector<u32> id(p.size());
    for (u32 i = 0; i < p.size(); i++) id[i] = i;
    int guard = (int)p.size() * (int)p.size() + 16;
    while (id.size() > 3 && guard-- > 0) {
        bool cut = false;
        for (size_t i = 0; i < id.size(); i++) {
            u32 a = id[(i + id.size() - 1) % id.size()], b = id[i], c = id[(i + 1) % id.size()];
            if (cross2(p[a], p[b], p[c]) <= 1e-12f) continue;      // 凹角
            bool inside = false;
            for (u32 q : id) {
                if (q == a || q == b || q == c) continue;
                if (cross2(p[a], p[b], p[q]) >= 0 && cross2(p[b], p[c], p[q]) >= 0 && cross2(p[c], p[a], p[q]) >= 0) { inside = true; break; }
            }
            if (inside) continue;
            tris.push_back(a); tris.push_back(b); tris.push_back(c);
            id.erase(id.begin() + (long)i);
            cut = true;
            break;
        }
        if (!cut) break;
    }
    if (id.size() == 3) { tris.push_back(id[0]); tris.push_back(id[1]); tris.push_back(id[2]); }
    else for (size_t i = 1; i + 1 < id.size(); i++) { tris.push_back(id[0]); tris.push_back(id[i]); tris.push_back(id[i + 1]); }   // 切不動（輪廓自己交叉）：扇形補完
}
}  // namespace
u32 PolyMesh::extrude(const std::vector<Vec2>& ol, f32 z0, f32 z1, u16 m) {
    u32 base = (u32)v.size();
    u32 n = (u32)ol.size();
    if (n < 3) return base;
    std::vector<Vec2> p = ol;
    f32 area = 0;
    for (u32 i = 0; i < n; i++) { Vec2 a = p[i], b = p[(i + 1) % n]; area += a.x * b.y - b.x * a.y; }
    if (area < 0) std::reverse(p.begin(), p.end());
    if (z1 < z0) std::swap(z0, z1);
    PSkin sk;
    for (u32 i = 0; i < n; i++) vert({p[i].x, p[i].y, z1}, sk);        // 前面（+Z）
    for (u32 i = 0; i < n; i++) vert({p[i].x, p[i].y, z0}, sk);        // 背面
    for (u32 i = 0; i < n; i++) { u32 j = (i + 1) % n; quad(base + i, base + n + i, base + n + j, base + j, m); }
    if (n == 4) { quad(base, base + 1, base + 2, base + 3, m); quad(base + n + 3, base + n + 2, base + n + 1, base + n, m); }
    else {
        std::vector<u32> t;
        earClip(p, t);
        for (size_t i = 0; i + 2 < t.size(); i += 3) { tri(base + t[i], base + t[i + 1], base + t[i + 2], m); tri(base + n + t[i + 2], base + n + t[i + 1], base + n + t[i], m); }
    }
    return base;
}
u32 PolyMesh::sweep(const std::vector<Vec3>& path, const std::function<f32(f32)>& radius, int seg, u16 m, bool capA, bool capB, f32 squash) {
    u32 base = (u32)v.size();
    size_t n = path.size();
    if (n < 2) return base;
    seg = mmax(seg, 3);
    std::vector<f32> acc(n, 0);
    for (size_t i = 1; i < n; i++) acc[i] = acc[i - 1] + len(path[i] - path[i - 1]);
    f32 total = mmax(acc[n - 1], 1e-9f);
    std::vector<std::vector<Vec3>> rs(n);
    Vec3 T = norm(path[1] - path[0]), N = perp(T);
    for (size_t i = 0; i < n; i++) {
        Vec3 t2 = norm(i == 0 ? path[1] - path[0] : i + 1 == n ? path[n - 1] - path[n - 2] : path[i + 1] - path[i - 1]);
        N = rot(qbetween(T, t2), N);                       // 平行輸送：斷面不會沿路亂轉
        N = norm(N - t2 * dot(N, t2));
        T = t2;
        Vec3 B = cross(T, N);
        f32 r = radius(acc[i] / total);
        rs[i].resize((size_t)seg);
        for (int k = 0; k < seg; k++) { f32 a = k * TAU / seg; rs[i][(size_t)k] = path[i] + N * (mcos(a) * r) + B * (msin(a) * r * squash); }
    }
    PSkin sk;
    rings(rs, sk, m, true, capA, capB);
    return base;
}
u32 PolyMesh::grid(Vec3 o, Vec3 ux, Vec3 uz, int nx, int nz, u16 m) {
    u32 base = (u32)v.size();
    nx = mmax(nx, 1); nz = mmax(nz, 1);
    PSkin sk;
    for (int j = 0; j <= nz; j++) for (int i = 0; i <= nx; i++) vert(o + ux * ((f32)i / nx) + uz * ((f32)j / nz), sk);
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
        u32 a = base + (u32)(j * (nx + 1) + i);
        quad(a, a + (u32)nx + 1, a + (u32)nx + 2, a + 1, m);
    }
    return base;
}

void PolyMesh::deform(const std::function<Vec3(Vec3)>& fn) {
    for (auto& x : v) x.p = fn(x.p);
}
f32 PolyMesh::volume() const {
    f64 vol = 0;
    for (auto& q : f) {
        Vec3 a = v[q.v[0]].p, b = v[q.v[1]].p, c = v[q.v[2]].p;
        vol += dot(a, cross(b, c));
        if (q.n == 4) { Vec3 d = v[q.v[3]].p; vol += dot(a, cross(c, d)); }
    }
    return (f32)(vol / 6);
}
void PolyMesh::weather(f32 wear, f32 dirt, f32 noiseScale, u32 seed) {
    if (wear <= 0 && dirt <= 0) return;
    Topo T;
    T.build(*this);
    std::vector<Vec3> n;
    vertexNormals(n);
    std::vector<Vec3> sum(v.size(), Vec3(0));
    std::vector<f32> cnt(v.size(), 0), el(v.size(), 0);
    for (auto& e : T.e) {
        f32 l = len(v[e.a].p - v[e.b].p);
        sum[e.a] = sum[e.a] + v[e.b].p; sum[e.b] = sum[e.b] + v[e.a].p;
        cnt[e.a] += 1; cnt[e.b] += 1; el[e.a] += l; el[e.b] += l;
    }
    for (size_t i = 0; i < v.size(); i++) {
        if (cnt[i] < 1) continue;
        // 這個頂點比鄰居的平均位置凸出多少（除以邊長，和網格的大小無關）
        f32 c = dot(n[i], v[i].p - sum[i] * (1 / cnt[i])) / mmax(el[i] / cnt[i], 1e-6f);
        f32 var = noiseScale > 0 ? 0.55f + 0.45f * fbm3(v[i].p * noiseScale, 3, seed) : 1.0f;
        f32 t = 1 + wear * msmooth(0.04f, 0.45f, c) * 0.55f * var - dirt * msmooth(0.03f, 0.4f, -c) * 0.6f * (1.5f - var * 0.5f);
        v[i].tint *= mclamp(t, 0.3f, 1.8f);
    }
}

void PolyMesh::fitLimit(int iters) {
    size_t n = v.size();
    std::vector<Vec3> target(n);
    for (size_t i = 0; i < n; i++) target[i] = v[i].p;
    for (int it = 0; it < iters; it++) {
        PolyMesh t = *this;
        t.subdivide(2);                      // 細分兩次之後，原本的頂點已經很接近它在極限曲面上的位置
        for (size_t i = 0; i < n; i++) v[i].p = v[i].p + (target[i] - t.v[i].p);
    }
}

int PolyMesh::cut(std::vector<f32>& fld, f32 iso, const std::function<bool(u32, u32)>& allow, const std::function<void(u32, u32, u32, f32)>& onNew, f32 snap) {
    for (auto& x : fld) if (mabs(x - iso) < snap) x = iso;
    std::unordered_map<u64, u32> split;
    size_t v0 = v.size();
    auto crossing = [&](u32 a, u32 b) -> i32 {
        f32 fa = fld[a] - iso, fb = fld[b] - iso;
        if (!(fa * fb < 0)) return -1;
        if (allow && !allow(a, b)) return -1;
        u64 k = ekey(a, b);
        auto it = split.find(k);
        if (it != split.end()) return (i32)it->second;
        u32 lo = a < b ? a : b, hi = a < b ? b : a;
        f32 t = (iso - fld[lo]) / (fld[hi] - fld[lo]);
        PVert x;
        const PVert &A = v[lo], &B = v[hi];
        x.p = lerp(A.p, B.p, t); x.s = skinLerp(A.s, B.s, t);
        x.ao = mlerp(A.ao, B.ao, t); x.tint = mlerp(A.tint, B.tint, t); x.a = mlerp(A.a, B.a, t); x.b = mlerp(A.b, B.b, t);
        x.src = -1;
        u32 id = (u32)v.size();
        v.push_back(x);
        fld.push_back(iso);
        if (onNew) onNew(id, lo, hi, t);
        split.emplace(k, id);
        return (i32)id;
    };
    std::vector<PFace> out;
    out.reserve(f.size() + f.size() / 4);
    auto emit = [&](const u32* p, int n, const PFace& q) {
        if (n < 3) return;
        PFace r = q;
        if (n == 3) { r.n = 3; r.v[0] = p[0]; r.v[1] = p[1]; r.v[2] = p[2]; r.v[3] = 0; out.push_back(r); return; }
        for (int i = 1; i + 1 < n; i += 2) {
            if (i + 2 < n) { r.n = 4; r.v[0] = p[0]; r.v[1] = p[i]; r.v[2] = p[i + 1]; r.v[3] = p[i + 2]; }
            else { r.n = 3; r.v[0] = p[0]; r.v[1] = p[i]; r.v[2] = p[i + 1]; r.v[3] = 0; }
            out.push_back(r);
        }
    };
    for (size_t fi = 0; fi < f.size(); fi++) {
        const PFace q = f[fi];
        u32 poly[8];
        u8 on[8];
        int n = 0;
        bool any = false;
        for (int k = 0; k < q.n; k++) {
            u32 a = q.v[k], b = q.v[(k + 1) % q.n];
            poly[n] = a; on[n] = fld[a] == iso; n++;
            i32 c = crossing(a, b);
            if (c >= 0) { poly[n] = (u32)c; on[n] = 1; n++; any = true; }
        }
        if (!any) { out.push_back(q); continue; }
        int first = -1, cnt = 0;
        for (int i = 0; i < n; i++) if (on[i]) { if (first < 0) first = i; cnt++; }
        if (cnt < 2) { emit(poly, n, q); continue; }
        // 從第一個「在線上」的頂點開始繞一圈：線上的頂點把多邊形分成幾段，每一段都在同一側。比 iso 大的那幾段各自切下來，剩下的是另一側
        u32 rest[8], piece[8];
        int nr = 0, np = 0;
        bool positive = false;
        rest[nr++] = poly[first];
        piece[np++] = poly[first];
        for (int s = 1; s <= n; s++) {
            int i = (first + s) % n;
            if (!on[i]) { piece[np++] = poly[i]; positive = fld[poly[i]] > iso; continue; }
            piece[np++] = poly[i];
            if (np > 2 && positive) emit(piece, np, q);
            else for (int k = 1; k < np - 1; k++) rest[nr++] = piece[k];
            if (s < n) rest[nr++] = poly[i];
            np = 0; piece[np++] = poly[i]; positive = false;
        }
        emit(rest, nr, q);
    }
    f.swap(out);
    if (!creases.empty() && !split.empty()) {
        std::vector<Crease> nc;
        for (auto& c : creases) { auto it = split.find(ekey(c.a, c.b)); if (it == split.end()) nc.push_back(c); else { nc.push_back({c.a, it->second, c.s}); nc.push_back({it->second, c.b, c.s}); } }
        creases.swap(nc);
    }
    return (int)(v.size() - v0);
}

// ───────────────────────────────────────────── 射線與遮蔽烘焙
u32 RayScene::split(u32 a, u32 n) {
    u32 id = (u32)nodes.size();
    nodes.push_back({});
    Vec3 lo(1e30f), hi(-1e30f);
    for (u32 i = a; i < a + n; i++) for (int k = 0; k < 3; k++) { Vec3 p = pos[idx[tri[i] * 3 + k]]; lo = vmin(lo, p); hi = vmax(hi, p); }
    nodes[id].lo = lo; nodes[id].hi = hi;
    if (n <= 4) { nodes[id].left = a; nodes[id].count = n; return id; }
    Vec3 clo(1e30f), chi(-1e30f);
    for (u32 i = a; i < a + n; i++) { clo = vmin(clo, cen[tri[i]]); chi = vmax(chi, cen[tri[i]]); }
    Vec3 e = chi - clo;
    int ax = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2);
    auto comp = [&](u32 t) { const Vec3& c = cen[t]; return ax == 0 ? c.x : ax == 1 ? c.y : c.z; };
    u32 mid = a + n / 2;
    std::nth_element(tri.begin() + a, tri.begin() + mid, tri.begin() + a + n, [&](u32 x, u32 y) { return comp(x) < comp(y); });
    nodes[id].count = 0;
    split(a, mid - a);                       // 左子節點一定緊接在自己後面，只需要記右邊
    u32 r = split(mid, a + n - mid);
    nodes[id].left = r;
    return id;
}
void RayScene::finish() {
    u32 n = (u32)(idx.size() / 3);
    tri.resize(n); cen.resize(n);
    for (u32 i = 0; i < n; i++) { tri[i] = i; cen[i] = (pos[idx[i * 3]] + pos[idx[i * 3 + 1]] + pos[idx[i * 3 + 2]]) * (1.0f / 3); }
    nodes.clear();
    nodes.reserve(n);
    if (n) split(0, n);
}
void RayScene::build(const Mesh& m) {
    pos.resize(m.v.size());
    for (size_t i = 0; i < m.v.size(); i++) pos[i] = m.v[i].p;
    idx = m.idx;
    finish();
}
void RayScene::build(const PolyMesh& m) {
    pos.resize(m.v.size());
    for (size_t i = 0; i < m.v.size(); i++) pos[i] = m.v[i].p;
    idx.clear();
    for (auto& q : m.f) {
        if (q.hidden) continue;
        idx.push_back(q.v[0]); idx.push_back(q.v[1]); idx.push_back(q.v[2]);
        if (q.n == 4) { idx.push_back(q.v[0]); idx.push_back(q.v[2]); idx.push_back(q.v[3]); }
    }
    finish();
}
f32 RayScene::hit(Vec3 o, Vec3 d, f32 tmin, f32 tmax, bool* back) const {
    if (back) *back = false;
    if (nodes.empty()) return tmax;
    Vec3 inv(1 / (mabs(d.x) > 1e-9f ? d.x : 1e-9f), 1 / (mabs(d.y) > 1e-9f ? d.y : 1e-9f), 1 / (mabs(d.z) > 1e-9f ? d.z : 1e-9f));
    u32 stack[64];
    int sp = 0;
    stack[sp++] = 0;
    f32 best = tmax;
    while (sp) {
        u32 id = stack[--sp];
        const Node& nd = nodes[id];
        f32 t0 = (nd.lo.x - o.x) * inv.x, t1 = (nd.hi.x - o.x) * inv.x;
        f32 a = mmin(t0, t1), b = mmax(t0, t1);
        t0 = (nd.lo.y - o.y) * inv.y; t1 = (nd.hi.y - o.y) * inv.y;
        a = mmax(a, mmin(t0, t1)); b = mmin(b, mmax(t0, t1));
        t0 = (nd.lo.z - o.z) * inv.z; t1 = (nd.hi.z - o.z) * inv.z;
        a = mmax(a, mmin(t0, t1)); b = mmin(b, mmax(t0, t1));
        if (b < mmax(a, tmin) || a > best) continue;
        if (nd.count) {
            for (u32 i = nd.left; i < nd.left + nd.count; i++) {
                u32 t = tri[i];
                Vec3 p0 = pos[idx[t * 3]], e1 = pos[idx[t * 3 + 1]] - p0, e2 = pos[idx[t * 3 + 2]] - p0;
                Vec3 pv = cross(d, e2);
                f32 det = dot(e1, pv);
                if (mabs(det) < 1e-14f) continue;
                f32 idet = 1 / det;
                Vec3 tv = o - p0;
                f32 u = dot(tv, pv) * idet;
                if (u < 0 || u > 1) continue;
                Vec3 qv = cross(tv, e1);
                f32 vv = dot(d, qv) * idet;
                if (vv < 0 || u + vv > 1) continue;
                f32 tt = dot(e2, qv) * idet;
                if (tt > tmin && tt < best) { best = tt; if (back) *back = det < 0; }
            }
        } else if (sp < 62) { stack[sp++] = nd.left; stack[sp++] = id + 1; }
    }
    return best;
}

namespace {
// 每個點朝外射 rays 條線；fn(i, 遮蔽後的亮度)
void aoRun(const RayScene& sc, size_t n, int rays, f32 maxDist, f32 strength, const std::function<void(size_t, Vec3&, Vec3&)>& get, const std::function<void(size_t, f32)>& put) {
    std::vector<Vec3> dirs(rays);
    for (int i = 0; i < rays; i++) {          // 半球上依餘弦分布的固定方向（黃金角螺旋）
        f32 u = (i + 0.5f) / rays, r = msqrt(u), ph = i * 2.39996323f;
        dirs[i] = {r * mcos(ph), r * msin(ph), msqrt(mmax(1 - u, 0.0f))};
    }
    auto work = [&](size_t a, size_t b) {
        for (size_t i = a; i < b; i++) {
            Vec3 p, nn;
            get(i, p, nn);
            Vec3 t = perp(nn), bt = cross(nn, t);
            f32 ang = mfract((f32)i * 0.61803399f) * TAU, ca = mcos(ang), sa = msin(ang);   // 每個點把方向組轉一個不同的角度，條紋才不會連成一片
            Vec3 t2 = t * ca + bt * sa, b2 = bt * ca - t * sa;
            Vec3 o = p + nn * 0.002f;
            f32 occ = 0;
            for (int k = 0; k < rays; k++) {
                Vec3 d = t2 * dirs[k].x + b2 * dirs[k].y + nn * dirs[k].z;
                f32 h = sc.hit(o, d, 0.0005f, maxDist);
                if (h < maxDist) occ += 1 - h / maxDist;
            }
            put(i, 1 - strength * msat(occ / rays * 1.6f));
        }
    };
#ifdef MO_THREADS
    unsigned nt = std::thread::hardware_concurrency();
    if (nt > 1 && n * (size_t)rays > 200000) {
        nt = nt > 16 ? 16 : nt;
        std::vector<std::thread> th;
        size_t per = (n + nt - 1) / nt;
        for (unsigned i = 0; i < nt; i++) { size_t a = i * per, b = a + per < n ? a + per : n; if (a < b) th.emplace_back(work, a, b); }
        for (auto& t : th) t.join();
        return;
    }
#endif
    work(0, n);
}
}  // namespace

void bakeAo(Mesh& m, int rays, f32 maxDist, f32 strength) {
    if (m.v.empty() || rays <= 0 || strength <= 0) return;
    RayScene sc;
    sc.build(m);
    aoRun(sc, m.v.size(), rays, maxDist, strength, [&](size_t i, Vec3& p, Vec3& n) { p = m.v[i].p; n = m.v[i].n; },
          [&](size_t i, f32 ao) { m.v[i].ao = (u8)(msat(m.v[i].ao / 255.0f * ao) * 255); });
}
void bakeAoGround(Mesh& m, f32 groundY, int rays, f32 maxDist, f32 strength, u32 skipKinds, bool ground) {
    if (m.v.empty() || rays <= 0 || strength <= 0) return;
    RayScene sc;
    sc.pos.resize(m.v.size());
    for (size_t i = 0; i < m.v.size(); i++) sc.pos[i] = m.v[i].p;
    sc.idx = m.idx;
    if (ground) {
        Aabb b = m.bounds();
        f32 ext = mmax(b.hi.x - b.lo.x, b.hi.z - b.lo.z) + maxDist * 4 + 1;
        Vec3 c((b.lo.x + b.hi.x) * 0.5f, groundY, (b.lo.z + b.hi.z) * 0.5f);
        u32 g0 = (u32)sc.pos.size();
        sc.pos.push_back(c + Vec3(-ext, 0, -ext)); sc.pos.push_back(c + Vec3(ext, 0, -ext)); sc.pos.push_back(c + Vec3(ext, 0, ext)); sc.pos.push_back(c + Vec3(-ext, 0, ext));
        for (u32 k : {0u, 2u, 1u, 0u, 3u, 2u}) sc.idx.push_back(g0 + k);
    }
    sc.finishScene();
    // 每個頂點周圍有哪些三角形
    size_t nv = m.v.size(), nt = m.idx.size() / 3;
    std::vector<u32> start(nv + 1, 0), inc(nt * 3);
    for (size_t i = 0; i < nt * 3; i++) start[m.idx[i] + 1]++;
    for (size_t i = 0; i < nv; i++) start[i + 1] += start[i];
    { std::vector<u32> fill(start.begin(), start.end() - 1); for (size_t i = 0; i < nt * 3; i++) inc[fill[m.idx[i]]++] = (u32)(i / 3); }
    std::vector<Vec3> dirs((size_t)rays);
    for (int i = 0; i < rays; i++) { f32 u = (i + 0.5f) / rays, r = msqrt(u), ph = i * 2.39996323f; dirs[(size_t)i] = {r * mcos(ph), r * msin(ph), msqrt(mmax(1 - u, 0.0f))}; }
    std::vector<f32> res(nv, 1);
    auto work = [&](size_t a, size_t b) {
        for (size_t i = a; i < b; i++) {
            if ((skipKinds >> m.v[i].kind) & 1) continue;
            u32 n = start[i + 1] - start[i];
            if (!n) continue;
            // 不在頂點上取樣（頂點常常埋在隔壁的零件裡），改在周圍每個面往裡縮一點的地方各取一次
            // 只看最大的四個面（倒角的小三角形不算數），結果照面積加權
            u32 pick[4] = {0, 0, 0, 0};
            f32 area[4] = {-1, -1, -1, -1};
            for (u32 s = 0; s < n; s++) {
                u32 t = inc[start[i] + s];
                f32 ar = len(cross(m.v[m.idx[t * 3 + 1]].p - m.v[m.idx[t * 3]].p, m.v[m.idx[t * 3 + 2]].p - m.v[m.idx[t * 3]].p));
                for (int k = 0; k < 4; k++) if (ar > area[k]) { for (int q = 3; q > k; q--) { area[q] = area[q - 1]; pick[q] = pick[q - 1]; } area[k] = ar; pick[k] = t; break; }
            }
            u32 use = n < 4 ? n : 4, per = (u32)rays / use;
            if (per < 4) per = 4;
            Vec3 p = m.v[i].p, vn = m.v[i].n;
            f32 occ = 0, cnt = 0;
            int valid = 0;
            for (u32 s = 0; s < use; s++) {
                u32 t = pick[s];
                if (area[s] < area[0] * 0.02f) continue;
                Vec3 p0 = m.v[m.idx[t * 3]].p, p1 = m.v[m.idx[t * 3 + 1]].p, p2 = m.v[m.idx[t * 3 + 2]].p;
                Vec3 fn = cross(p1 - p0, p2 - p0);
                f32 fl = len(fn);
                if (fl < 1e-12f) continue;
                fn = fn * (1 / fl);
                Vec3 nn = dot(vn, fn) > 0.2f ? vn : fn;
                Vec3 o = p + ((p0 + p1 + p2) * (1.0f / 3) - p) * 0.3f + fn * 0.003f;
                if (ground && o.y < groundY + 0.004f) o.y = groundY + 0.004f;
                Vec3 tg = perp(nn), bt = cross(nn, tg);
                f32 ang = mfract((f32)(i * 7 + s) * 0.61803399f) * TAU, ca = mcos(ang), sa = msin(ang);
                Vec3 t2 = tg * ca + bt * sa, b2 = bt * ca - tg * sa;
                f32 o1 = 0;
                u32 inside = 0;
                for (u32 k = 0; k < per; k++) {
                    const Vec3& dd = dirs[(size_t)(k * (u32)rays / per)];
                    Vec3 d = t2 * dd.x + b2 * dd.y + nn * dd.z;
                    bool back;
                    f32 h = sc.hit(o, d, 0.0005f, maxDist, &back);
                    if (h < maxDist) { o1 += 1 - h / maxDist; if (back) inside++; }
                }
                if (inside * 10 > per * 7) continue;      // 幾乎每條線都打在別人的背面：這個取樣點埋在別的零件裡，不算
                occ += o1 * area[s]; cnt += per * area[s]; valid++;
            }
            res[i] = valid ? 1 - strength * msat(occ / cnt * 1.6f) : 1 - strength * 0.55f;
        }
    };
#ifdef MO_THREADS
    unsigned nth = std::thread::hardware_concurrency();
    if (nth > 1 && nv * (size_t)rays > 200000) {
        nth = nth > 16 ? 16 : nth;
        std::vector<std::thread> th;
        size_t per = (nv + nth - 1) / nth;
        for (unsigned i = 0; i < nth; i++) { size_t a = i * per, b = a + per < nv ? a + per : nv; if (a < b) th.emplace_back(work, a, b); }
        for (auto& t : th) t.join();
    } else
#endif
    work(0, nv);
    for (size_t i = 0; i < nv; i++) m.v[i].ao = (u8)(msat(m.v[i].ao / 255.0f * res[i]) * 255);
}
void bakeAo(PolyMesh& m, int rays, f32 maxDist, f32 strength) {
    if (m.v.empty() || rays <= 0 || strength <= 0) return;
    RayScene sc;
    sc.build(m);
    std::vector<Vec3> nrm;
    m.vertexNormals(nrm);
    aoRun(sc, m.v.size(), rays, maxDist, strength, [&](size_t i, Vec3& p, Vec3& n) { p = m.v[i].p; n = nrm[i]; },
          [&](size_t i, f32 ao) { m.v[i].ao *= ao; });
}

}  // namespace mo
