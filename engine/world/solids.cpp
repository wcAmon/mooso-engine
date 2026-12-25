#include "solids.h"

namespace mo {
namespace {
const int CELLS = 8;
f32 tileH(const Solids::Tile& t, f32 cell, f32 lx, f32 lz) {
    f32 fx = mclamp(lx / cell, 0.0f, (f32)NODE_N - 0.001f), fz = mclamp(lz / cell, 0.0f, (f32)NODE_N - 0.001f);
    int ix = (int)fx, iz = (int)fz;
    fx -= ix; fz -= iz;
    const i16* h = t.h.data() + (size_t)iz * (NODE_N + 1) + ix;
    f32 h00 = h[0], h10 = h[1], h01 = h[NODE_N + 1], h11 = h[NODE_N + 2];
    f32 v = fx + fz <= 1 ? h00 + fx * (h10 - h00) + fz * (h01 - h00) : h11 + (1 - fx) * (h01 - h11) + (1 - fz) * (h10 - h11);   // 和網格同一條對角線
    return v * HEIGHT_UNIT;
}
// 沿著線走過 2D 格子。visit(ix, iz, t0, t1) 回傳 false 就停
template <class F> void dda2(f64 ox, f64 oz, f32 dx, f32 dz, f32 maxT, f64 cell, F visit) {
    i64 ix = (i64)mfloor((f32)(ox / cell)), iz = (i64)mfloor((f32)(oz / cell));
    if (ox / cell < (f64)ix) ix--;
    if (oz / cell < (f64)iz) iz--;
    if (ox / cell >= (f64)ix + 1) ix++;
    if (oz / cell >= (f64)iz + 1) iz++;
    int sx = dx > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
    f32 tx = mabs(dx) > 1e-7f ? (f32)(((dx > 0 ? ix + 1 : ix) * cell - ox) / dx) : 1e30f;
    f32 tz = mabs(dz) > 1e-7f ? (f32)(((dz > 0 ? iz + 1 : iz) * cell - oz) / dz) : 1e30f;
    f32 ddx = mabs(dx) > 1e-7f ? (f32)(cell / mabs(dx)) : 1e30f, ddz = mabs(dz) > 1e-7f ? (f32)(cell / mabs(dz)) : 1e30f;
    f32 t = 0;
    for (int guard = 0; guard < 4096; guard++) {
        f32 t1 = mmin(mmin(tx, tz), maxT);
        if (!visit((i32)ix, (i32)iz, t, t1)) return;
        if (t1 >= maxT) return;
        t = t1;
        if (tx < tz) { ix += sx; tx += ddx; } else { iz += sz; tz += ddz; }
    }
}
// 線 vs 轉過的方塊（線已經換到這一塊的座標）
bool rayBox(const Solids::Solid& b, Vec3 o, Vec3 d, f32 tmax, f32& tOut, Vec3& nOut) {
    f32 rx = o.x - b.cx, rz = o.z - b.cz;
    f32 lx = rx * b.c - rz * b.s, lz = rx * b.s + rz * b.c, ldx = d.x * b.c - d.z * b.s, ldz = d.x * b.s + d.z * b.c;
    f32 t0 = 0, t1 = tmax; int axis = -1; f32 sign = 0;
    auto slab = [&](f32 p, f32 dd, f32 lo, f32 hi, int ax) {
        if (mabs(dd) < 1e-7f) return p >= lo && p <= hi;
        f32 a = (lo - p) / dd, c = (hi - p) / dd; f32 sg = -1;
        if (a > c) { f32 q = a; a = c; c = q; sg = 1; }
        if (a > t0) { t0 = a; axis = ax; sign = sg; }
        if (c < t1) t1 = c;
        return t0 <= t1;
    };
    if (!slab(lx, ldx, -b.hx, b.hx, 0) || !slab(o.y, d.y, b.y0, b.y1, 1) || !slab(lz, ldz, -b.hz, b.hz, 2)) return false;
    if (axis < 0) return false;                 // 起點在裡面：不算打到（由 inside() 處理）
    tOut = t0;
    Vec3 ln = axis == 0 ? Vec3(sign, 0, 0) : axis == 1 ? Vec3(0, sign, 0) : Vec3(0, 0, sign);
    nOut = Vec3(ln.x * b.c + ln.z * b.s, ln.y, -ln.x * b.s + ln.z * b.c);
    return true;
}
}  // namespace

void Solids::add(const NodeData& n, const std::function<const PropInfo*(int)>& propInfo) {
    Tile& t = tiles[key(n.nx, n.nz)];
    t = Tile();
    t.nx = n.nx; t.nz = n.nz; t.h = n.h; t.col = n.col; t.hmin = n.hmin; t.hmax = n.hmax;
    for (auto& b : n.boxes) {
        Solid s; s.cx = (b.lo.x + b.hi.x) * 0.5f; s.cz = (b.lo.z + b.hi.z) * 0.5f; s.hx = (b.hi.x - b.lo.x) * 0.5f; s.hz = (b.hi.z - b.lo.z) * 0.5f; s.c = 1; s.s = 0;
        s.y0 = b.lo.y; s.y1 = b.hi.y; s.albedo = b.color; s.emissive = b.emissive; s.flags = (b.flags & BOX_NOCOLLIDE) ? 1 : 0;
        t.solids.push_back(s);
    }
    for (auto& i : n.inst) {
        const PropInfo* p = propInfo ? propInfo(i.prop) : nullptr;
        if (!p || !p->solid || !p->box.valid()) continue;
        Vec3 c = p->box.center() * i.scale, h = p->box.half() * i.scale;
        if (h.x < 0.04f || h.z < 0.04f) continue;
        Solid s; s.c = mcos(i.yaw); s.s = msin(i.yaw);
        s.cx = i.x + c.x * s.c + c.z * s.s; s.cz = i.z - c.x * s.s + c.z * s.c;
        s.hx = h.x; s.hz = h.z; s.y0 = i.y + p->box.lo.y * i.scale; s.y1 = i.y + p->box.hi.y * i.scale; s.albedo = p->albedo; s.emissive = p->emissive; s.flags = 0;
        t.solids.push_back(s);
    }
    // 分到 8×8 格
    const f32 cs = chunk / CELLS;
    std::vector<std::vector<u16>> cells(CELLS * CELLS);
    for (size_t si = 0; si < t.solids.size() && si < 65535; si++) {
        const Solid& s = t.solids[si];
        f32 ex = mabs(s.hx * s.c) + mabs(s.hz * s.s), ez = mabs(s.hx * s.s) + mabs(s.hz * s.c);
        int x0 = mclamp((int)mfloor((s.cx - ex) / cs), 0, CELLS - 1), x1 = mclamp((int)mfloor((s.cx + ex) / cs), 0, CELLS - 1);
        int z0 = mclamp((int)mfloor((s.cz - ez) / cs), 0, CELLS - 1), z1 = mclamp((int)mfloor((s.cz + ez) / cs), 0, CELLS - 1);
        for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) cells[(size_t)z * CELLS + x].push_back((u16)si);
    }
    t.cellStart.resize(CELLS * CELLS + 1);
    for (int i = 0; i < CELLS * CELLS; i++) { t.cellStart[i] = (u16)t.cellItems.size(); t.cellItems.insert(t.cellItems.end(), cells[i].begin(), cells[i].end()); }
    t.cellStart[CELLS * CELLS] = (u16)t.cellItems.size();
}

const Solids::Tile* Solids::at(f64 x, f64 z) const {
    i32 nx = (i32)mfloor((f32)(x / chunk)), nz = (i32)mfloor((f32)(z / chunk));
    if (x < (f64)nx * chunk) nx--; else if (x >= (f64)(nx + 1) * chunk) nx++;
    if (z < (f64)nz * chunk) nz--; else if (z >= (f64)(nz + 1) * chunk) nz++;
    auto it = tiles.find(key(nx, nz));
    return it == tiles.end() ? nullptr : &it->second;
}
bool Solids::height(f64 x, f64 z, f32& out) const {
    const Tile* t = at(x, z);
    if (!t) return false;
    out = tileH(*t, chunk / NODE_N, (f32)(x - (f64)t->nx * chunk), (f32)(z - (f64)t->nz * chunk));
    return true;
}

bool Solids::collide(f64& x, f64& z, f32 y, f32 h, f32 r) const {
    bool any = false;
    const f32 cs = chunk / CELLS;
    for (int pass = 0; pass < 2; pass++) {
        const Tile* seenT[4]; int seenC[4]; int ns = 0;
        for (int k = 0; k < 4; k++) {
            f64 px = x + (k & 1 ? r : -r), pz = z + (k & 2 ? r : -r);
            const Tile* t = at(px, pz);
            if (!t) continue;
            int cx = mclamp((int)((px - (f64)t->nx * chunk) / cs), 0, CELLS - 1), cz = mclamp((int)((pz - (f64)t->nz * chunk) / cs), 0, CELLS - 1), ci = cz * CELLS + cx;
            bool dup = false;
            for (int q = 0; q < ns; q++) if (seenT[q] == t && seenC[q] == ci) dup = true;
            if (dup) continue;
            seenT[ns] = t; seenC[ns] = ci; ns++;
            f32 lx = (f32)(x - (f64)t->nx * chunk), lz = (f32)(z - (f64)t->nz * chunk);
            for (u16 q = t->cellStart[ci]; q < t->cellStart[ci + 1]; q++) {
                const Solid& s = t->solids[t->cellItems[q]];
                if ((s.flags & 1) || y >= s.y1 - 0.3f || y + h <= s.y0) continue;
                f32 rx = lx - s.cx, rz = lz - s.cz, bx = rx * s.c - rz * s.s, bz = rx * s.s + rz * s.c;
                f32 qx = mclamp(bx, -s.hx, s.hx), qz = mclamp(bz, -s.hz, s.hz), dx = bx - qx, dz = bz - qz, d2 = dx * dx + dz * dz;
                if (d2 >= r * r) continue;
                f32 px2, pz2;
                if (d2 > 1e-8f) { f32 d = msqrt(d2), push = (r - d) / d; px2 = dx * push; pz2 = dz * push; }
                else {             // 圓心在方塊裡：往最近的那一面推出去
                    f32 ex = s.hx - mabs(bx), ez = s.hz - mabs(bz);
                    if (ex < ez) { px2 = (bx >= 0 ? 1.0f : -1.0f) * (ex + r); pz2 = 0; } else { px2 = 0; pz2 = (bz >= 0 ? 1.0f : -1.0f) * (ez + r); }
                }
                f32 wx = px2 * s.c + pz2 * s.s, wz = -px2 * s.s + pz2 * s.c;
                x += wx; z += wz; lx += wx; lz += wz;
                any = true;
            }
        }
        if (!any) break;
    }
    return any;
}

bool Solids::inside(f64 x, f32 y, f64 z) const {
    const Tile* t = at(x, z);
    if (!t) return false;
    f32 lx = (f32)(x - (f64)t->nx * chunk), lz = (f32)(z - (f64)t->nz * chunk);
    if (y < tileH(*t, chunk / NODE_N, lx, lz) - 0.25f) return true;
    const f32 cs = chunk / CELLS;
    int ci = mclamp((int)(lz / cs), 0, CELLS - 1) * CELLS + mclamp((int)(lx / cs), 0, CELLS - 1);
    for (u16 q = t->cellStart[ci]; q < t->cellStart[ci + 1]; q++) {
        const Solid& s = t->solids[t->cellItems[q]];
        if (y < s.y0 || y > s.y1) continue;
        f32 rx = lx - s.cx, rz = lz - s.cz, bx = rx * s.c - rz * s.s, bz = rx * s.s + rz * s.c;
        if (mabs(bx) < s.hx && mabs(bz) < s.hz) return true;
    }
    return false;
}

bool Solids::raycast(f64 ox, f32 oy, f64 oz, Vec3 d, f32 maxT, RayHit& hit, bool terrain) const {
    f32 best = maxT; bool found = false;
    const f32 cs = chunk / CELLS, cell = chunk / NODE_N;
    dda2(ox, oz, d.x, d.z, maxT, chunk, [&](i32 nx, i32 nz, f32 t0, f32 t1) {
        if (t0 > best) return false;
        auto it = tiles.find(key(nx, nz));
        if (it == tiles.end()) return true;
        const Tile& t = it->second;
        Vec3 o((f32)(ox - (f64)nx * chunk), oy, (f32)(oz - (f64)nz * chunk));
        // 實心物：沿著線走過這一塊裡的小格
        if (!t.solids.empty()) {
            f32 a = mmax(t0 - 0.01f, 0.0f);
            Vec3 e = o + d * a;
            dda2(mclamp(e.x, 0.001f, chunk - 0.001f), mclamp(e.z, 0.001f, chunk - 0.001f), d.x, d.z, mmin(t1, best) - a + 0.02f, cs, [&](i32 cx, i32 cz, f32 c0, f32) {
                if (cx < 0 || cz < 0 || cx >= CELLS || cz >= CELLS) return false;
                if (a + c0 > best) return false;
                int ci = cz * CELLS + cx;
                for (u16 q = t.cellStart[ci]; q < t.cellStart[ci + 1]; q++) {
                    const Solid& s = t.solids[t.cellItems[q]];
                    f32 th; Vec3 n;
                    if (rayBox(s, o, d, best, th, n) && th < best) { best = th; found = true; hit.t = th; hit.n = n; hit.albedo = s.albedo; hit.emissive = s.emissive; hit.what = 1; }
                }
                return true;
            });
        }
        if (terrain) {
            f32 ya = oy + d.y * t0, yb = oy + d.y * mmin(t1, best);
            if (mmin(ya, yb) <= t.hmax + 0.01f) {
                f32 horiz = msqrt(d.x * d.x + d.z * d.z);
                f32 step = horiz > 1e-4f ? cell / horiz : 1e9f;
                step = mmin(step, mmax((t1 - t0) * 0.5f, 0.05f));
                f32 tp = t0, end = mmin(t1, best);
                auto over = [&](f32 tt) { return oy + d.y * tt - tileH(t, cell, o.x + d.x * tt, o.z + d.z * tt); };
                f32 hp = over(tp);
                if (hp < 0 && t0 <= 1e-4f) return true;          // 起點就在地面下：這一塊不算
                for (f32 tt = t0 + step; ; tt += step) {
                    bool lastStep = tt >= end;
                    if (lastStep) tt = end;
                    f32 hc = over(tt);
                    if (hc < 0) {
                        f32 lo = tp, hi = tt;
                        for (int k = 0; k < 6; k++) { f32 mid = (lo + hi) * 0.5f; if (over(mid) < 0) hi = mid; else lo = mid; }
                        if (hi < best) {
                            best = hi; found = true; hit.t = hi; hit.what = 0; hit.emissive = 0;
                            f32 px = o.x + d.x * hi, pz = o.z + d.z * hi;
                            f32 sx = (tileH(t, cell, px + 0.5f, pz) - tileH(t, cell, px - 0.5f, pz)), sz = (tileH(t, cell, px, pz + 0.5f) - tileH(t, cell, px, pz - 0.5f));
                            hit.n = norm(Vec3(-sx, 1, -sz));
                            int ix = mclamp((int)(px / cell + 0.5f), 0, NODE_N), iz = mclamp((int)(pz / cell + 0.5f), 0, NODE_N);
                            const u8* c = &t.col[((size_t)iz * (NODE_N + 1) + ix) * 4];
                            hit.albedo = {c[0], c[1], c[2]};
                        }
                        break;
                    }
                    tp = tt; hp = hc;
                    if (lastStep) break;
                }
            }
        }
        return true;
    });
    return found;
}

}  // namespace mo
