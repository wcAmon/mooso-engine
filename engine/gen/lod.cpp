// 減面（Garland–Heckbert 的二次誤差法）。Blender 的 Decimate › Collapse 是同一套做法。
// 這裡只做「把一個頂點併到邊另一頭的頂點」（不算新的位置），所以顏色、材質、遮蔽、骨頭權重都原封不動帶過去。
#include <algorithm>
#include <queue>
#include <unordered_map>

#include "mesh.h"

namespace mo {

namespace {
struct Quadric {
    f64 a[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};      // 對稱的 4×4：xx xy xz xw yy yz yw zz zw ww
    void plane(Vec3 n, f64 d, f64 w) {
        f64 x = n.x, y = n.y, z = n.z;
        a[0] += w * x * x; a[1] += w * x * y; a[2] += w * x * z; a[3] += w * x * d;
        a[4] += w * y * y; a[5] += w * y * z; a[6] += w * y * d;
        a[7] += w * z * z; a[8] += w * z * d; a[9] += w * d * d;
    }
    void add(const Quadric& o) { for (int i = 0; i < 10; i++) a[i] += o.a[i]; }
    f64 eval(Vec3 p) const {
        f64 x = p.x, y = p.y, z = p.z;
        return a[0] * x * x + 2 * a[1] * x * y + 2 * a[2] * x * z + 2 * a[3] * x + a[4] * y * y + 2 * a[5] * y * z + 2 * a[6] * y + a[7] * z * z + 2 * a[8] * z + a[9];
    }
};
struct Cand { f64 cost; u32 u, v, su, sv; bool operator<(const Cand& o) const { return cost > o.cost; } };
inline u64 ekey(u32 a, u32 b) { return a < b ? ((u64)a << 32) | b : ((u64)b << 32) | a; }
}  // namespace

size_t decimate(Mesh& m, size_t target, f32 maxError) {
    size_t nt = m.idx.size() / 3;
    if (nt <= target || m.v.empty()) return nt;
    // 位置相同的頂點（銳利邊、顏色交界會把一個點拆成好幾個）算同一個點
    Aabb bb = m.bounds();
    f32 ext = mmax(mmax(bb.hi.x - bb.lo.x, bb.hi.y - bb.lo.y), mmax(bb.hi.z - bb.lo.z, 1e-6f));
    f64 q = 1048576.0 / ext;
    std::unordered_map<u64, u32> pmap;
    pmap.reserve(m.v.size() * 2);
    std::vector<u32> pid(m.v.size());
    std::vector<Vec3> pos;
    std::vector<std::vector<u32>> wedges;
    for (size_t i = 0; i < m.v.size(); i++) {
        Vec3 p = m.v[i].p;
        u64 k = ((u64)((p.x - bb.lo.x) * q + 0.5) << 42) | ((u64)((p.y - bb.lo.y) * q + 0.5) << 21) | (u64)((p.z - bb.lo.z) * q + 0.5);
        auto it = pmap.find(k);
        if (it == pmap.end()) { it = pmap.emplace(k, (u32)pos.size()).first; pos.push_back(p); wedges.emplace_back(); }
        pid[i] = it->second;
        wedges[it->second].push_back((u32)i);
    }
    size_t np = pos.size();
    std::vector<u32> tri(m.idx);                       // 每個三角形的三個頂點（會被改寫）
    std::vector<u8> alive(nt, 1);
    std::vector<std::vector<u32>> inc(np);             // 每個點周圍的三角形
    std::vector<Quadric> Q(np);
    std::unordered_map<u64, u32> ecount;
    ecount.reserve(nt * 3);
    size_t live = 0;
    for (size_t t = 0; t < nt; t++) {
        u32 a = pid[tri[t * 3]], b = pid[tri[t * 3 + 1]], c = pid[tri[t * 3 + 2]];
        if (a == b || b == c || a == c) { alive[t] = 0; continue; }
        Vec3 n = cross(pos[b] - pos[a], pos[c] - pos[a]);
        f32 area = len(n) * 0.5f;
        if (area < 1e-14f) { alive[t] = 0; continue; }
        n = n * (0.5f / area);
        live++;
        for (u32 x : {a, b, c}) { inc[x].push_back((u32)t); Q[x].plane(n, -(f64)dot(n, pos[a]), area); }
        ecount[ekey(a, b)]++; ecount[ekey(b, c)]++; ecount[ekey(c, a)]++;
    }
    // 開口的邊：加一片垂直的平面把它「釘住」，邊緣才不會縮進去
    for (size_t t = 0; t < nt; t++) {
        if (!alive[t]) continue;
        u32 p3[3] = {pid[tri[t * 3]], pid[tri[t * 3 + 1]], pid[tri[t * 3 + 2]]};
        Vec3 n = norm(cross(pos[p3[1]] - pos[p3[0]], pos[p3[2]] - pos[p3[0]]));
        for (int k = 0; k < 3; k++) {
            u32 a = p3[k], b = p3[(k + 1) % 3];
            if (ecount[ekey(a, b)] != 1) continue;
            Vec3 e = pos[b] - pos[a];
            Vec3 pn = norm(cross(e, n));
            f64 w = (f64)len2(e) * 8;
            Q[a].plane(pn, -(f64)dot(pn, pos[a]), w); Q[b].plane(pn, -(f64)dot(pn, pos[a]), w);
        }
    }
    std::vector<u32> stamp(np, 0);
    std::vector<u8> dead(np, 0);
    std::vector<u32> kinds(np, 0);
    for (size_t i = 0; i < m.v.size(); i++) kinds[pid[i]] |= 1u << (m.v[i].kind & 31);
    std::priority_queue<Cand> heap;
    auto push = [&](u32 u, u32 v) {                    // 把 u 併到 v
        Quadric s = Q[u];
        s.add(Q[v]);
        f64 l2 = len2(pos[u] - pos[v]);
        f64 c = mmax(s.eval(pos[v]), 0.0) + 1e-3 * l2 * l2;
        if (kinds[u] & ~kinds[v]) c = c * 4 + 1e-7;    // 會吃掉一種材質的邊界：貴一點
        heap.push({c, u, v, stamp[u], stamp[v]});
    };
    for (auto& e : ecount) { u32 a = (u32)(e.first >> 32), b = (u32)e.first; push(a, b); push(b, a); }
    std::vector<u32> wmap(m.v.size());
    const f64 limit = (f64)maxError * maxError * ext * ext;      // maxError 是相對於物件大小的比例
    while (live > target && !heap.empty()) {
        Cand c = heap.top();
        heap.pop();
        if (dead[c.u] || dead[c.v] || stamp[c.u] != c.su || stamp[c.v] != c.sv) continue;
        if (c.cost > limit) break;
        u32 u = c.u, v = c.v;
        // 併過去之後，周圍的面不能翻過來，也不能變成一條線
        bool ok = true;
        for (u32 t : inc[u]) {
            if (!alive[t]) continue;
            u32 p3[3] = {pid[tri[t * 3]], pid[tri[t * 3 + 1]], pid[tri[t * 3 + 2]]};
            if (p3[0] == v || p3[1] == v || p3[2] == v) continue;
            Vec3 a = pos[p3[0]], b = pos[p3[1]], cc = pos[p3[2]];
            Vec3 n0 = cross(b - a, cc - a);
            if (p3[0] == u) a = pos[v]; else if (p3[1] == u) b = pos[v]; else cc = pos[v];
            Vec3 n1 = cross(b - a, cc - a);
            f32 l0 = len(n0), l1 = len(n1);
            if (l1 < l0 * 1e-3f || dot(n0, n1) < 0.25f * l0 * l1) { ok = false; break; }
        }
        if (!ok) continue;
        // u 的每個分身換成 v 那邊最像的一個（法線最接近、材質相同優先）
        for (u32 wu : wedges[u]) {
            f32 best = -1e9f; u32 bw = wedges[v][0];
            const Vtx& x = m.v[wu];
            for (u32 wv : wedges[v]) {
                const Vtx& y = m.v[wv];
                f32 sc = dot(x.n, y.n) + (x.kind == y.kind ? 2.0f : 0.0f) - (mabs((f32)x.c.r - y.c.r) + mabs((f32)x.c.g - y.c.g) + mabs((f32)x.c.b - y.c.b)) * (1.0f / 400.0f);
                if (sc > best) { best = sc; bw = wv; }
            }
            wmap[wu] = bw;
        }
        for (u32 t : inc[u]) {
            if (!alive[t]) continue;
            bool hasV = false;
            for (int k = 0; k < 3; k++) if (pid[tri[t * 3 + k]] == v) hasV = true;
            if (hasV) { alive[t] = 0; live--; continue; }
            for (int k = 0; k < 3; k++) if (pid[tri[t * 3 + k]] == u) tri[t * 3 + k] = wmap[tri[t * 3 + k]];
            inc[v].push_back(t);
        }
        inc[u].clear(); inc[u].shrink_to_fit();
        dead[u] = 1;
        Q[v].add(Q[u]);
        kinds[v] |= kinds[u];
        stamp[v]++;
        // v 周圍的邊重新估價
        std::vector<u32>& iv = inc[v];
        iv.erase(std::remove_if(iv.begin(), iv.end(), [&](u32 t) { return !alive[t]; }), iv.end());
        std::vector<u32> nb;
        for (u32 t : iv) for (int k = 0; k < 3; k++) { u32 x = pid[tri[t * 3 + k]]; if (x != v) nb.push_back(x); }
        std::sort(nb.begin(), nb.end());
        nb.erase(std::unique(nb.begin(), nb.end()), nb.end());
        for (u32 x : nb) { push(x, v); push(v, x); }
    }
    // 重新整理：只留還在用的頂點
    std::vector<u32> remap(m.v.size(), 0xffffffffU);
    std::vector<Vtx> nv;
    std::vector<u32> ni;
    ni.reserve(live * 3);
    for (size_t t = 0; t < nt; t++) {
        if (!alive[t]) continue;
        for (int k = 0; k < 3; k++) {
            u32 i = tri[t * 3 + k];
            if (remap[i] == 0xffffffffU) { remap[i] = (u32)nv.size(); nv.push_back(m.v[i]); }
            ni.push_back(remap[i]);
        }
    }
    m.v.swap(nv);
    m.idx.swap(ni);
    // 併了很多次之後，有些角的法線已經和它所在的面對不上（例如側面用到了頂面的頂點）。
    // 這種角改用面自己的法線：不修的話明暗不對，影子的偏移也會算錯（側面出現一片雜點）。
    // 葉子和草的法線是故意朝樹冠外的，不動
    if (!m.twoSided) {
        std::unordered_map<u64, u32> split;
        size_t nv0 = m.v.size();
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            Vec3 a = m.v[m.idx[t]].p, b = m.v[m.idx[t + 1]].p, c = m.v[m.idx[t + 2]].p;
            Vec3 fn = cross(b - a, c - a);
            f32 l = len(fn);
            if (l < 1e-12f) continue;
            fn = fn / l;
            for (int k = 0; k < 3; k++) {
                u32 i = m.idx[t + k];
                if (i >= nv0 || m.v[i].kind == K_LEAF || m.v[i].kind == K_GRASS || dot(m.v[i].n, fn) >= 0.6f) continue;
                // 同一個頂點、同一個方向的面共用一個新頂點
                u64 key = ((u64)i << 30) | ((u64)(u32)(fn.x * 500 + 512) << 20) | ((u64)(u32)(fn.y * 500 + 512) << 10) | (u64)(u32)(fn.z * 500 + 512);
                auto it = split.find(key);
                if (it == split.end()) {
                    Vtx x = m.v[i];
                    x.n = fn;
                    it = split.emplace(key, (u32)m.v.size()).first;
                    m.v.push_back(x);
                }
                m.idx[t + k] = it->second;
            }
        }
    }
    return m.idx.size() / 3;
}

}  // namespace mo
