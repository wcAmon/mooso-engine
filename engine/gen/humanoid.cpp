// 人形（characters 的 "form"）：同一副骨架、同一套身材參數，身體換成一塊一塊的剛體零件——機關人（板甲、方塊魔像、木偶）與骷髏。
// 做法：body.cpp 先把樣板身體照身材變形，量出各處的粗細（BodyMeasure：軀幹每一段的寬與前後、四肢沿路的半徑、腳掌的範圍）；
// 這裡沿著每根骨頭放樣出零件（超橢圓斷面的管、球、方塊；頭骨與骨盆用距離場），每一塊只綁一根骨頭，關節處放球或軸，
// 所以怎麼彎都不會扭曲，也不需要權重。最後倒角、風化、烘遮蔽。服裝、武器、動作（含 Kimodo 鍛造的）和人共用。
#include "humanoid.h"

#include "poly.h"

namespace mo {

f32 BodyMeasure::yAt(f32 s) const {
    s = mclamp(s, 0.0f, 5.0f);
    int i = mmin((int)s, 4);
    return mlerp(yS[i], yS[i + 1], s - i);
}
f32 BodyMeasure::limbR(int c, f32 s, f32 win) const {
    const Vec3* J = sk->rest;
    int side = (c == 2 || c == 4) ? 1 : 0;
    bool arm = c <= 2;
    int b0 = arm ? (side ? B_UARM_R : B_UARM_L) : (side ? B_THIGH_R : B_THIGH_L);
    int seg = s < 1 ? 0 : 1;
    Vec3 a = J[b0 + seg], b = J[b0 + seg + (arm && seg ? 2 : 1)];   // 手臂的第二段是前臂 → 手掌（中間隔著扭轉骨）
    Vec3 d = norm(b - a);
    for (int tries = 0; tries < 4; tries++, win *= 1.8f) {
        f32 sum = 0;
        int n = 0;
        for (size_t i = 0; i < p.size(); i++) {
            if (chain[i] != c || mabs(co[i] - s) > win) continue;
            Vec3 r = p[i] - a;
            sum += len(r - d * dot(r, d));
            n++;
        }
        if (n >= 3) return sum / n;
    }
    return 0.05f * u;
}
BodyMeasure::Trunk BodyMeasure::trunk(f32 s, f32 win) const {
    Trunk t{yAt(s), 0, 0, 0};
    for (int tries = 0; tries < 4; tries++, win *= 1.8f) {
        int n = 0;
        f32 z0 = 1e9f, z1 = -1e9f, rx = 0;
        for (size_t i = 0; i < p.size(); i++) {
            if (chain[i] != 0 || mabs(co[i] - s) > win) continue;
            rx = mmax(rx, mabs(p[i].x)); z0 = mmin(z0, p[i].z); z1 = mmax(z1, p[i].z);
            n++;
        }
        if (n >= 4) { t.rx = rx; t.z0 = z0; t.z1 = z1; return t; }
    }
    t.rx = 0.1f * u; t.z0 = -0.08f * u; t.z1 = 0.08f * u;
    return t;
}
void BodyMeasure::footBox(int side, Vec3& lo, Vec3& hi) const {
    lo = Vec3(1e9f); hi = Vec3(-1e9f);
    for (size_t i = 0; i < p.size(); i++) {
        if (chain[i] != 3 + side || co[i] < 2.02f) continue;
        for (int k = 0; k < 3; k++) { lo[k] = mmin(lo[k], p[i][k]); hi[k] = mmax(hi[k], p[i][k]); }
    }
}


namespace {

const Vec3 FRONT(0, 0, -1), UP(0, 1, 0);

f32 spow(f32 x, f32 e) { return x < 0 ? -mpow(-x, e) : mpow(x, e); }

PMat fmat(u8 kind, Rgb8 c, f32 hard) {
    PMat m;
    m.kind = kind; m.c = c; m.hard = hard;
    switch (kind) {
        case K_STEEL: m.rough = 96; m.metal = 255; break;
        case K_GOLD: m.rough = 90; m.metal = 255; break;
        case K_RUST: m.rough = 165; m.metal = 220; break;
        case K_CHAIN: m.rough = 120; m.metal = 230; break;
        case K_GLOSS: m.rough = 60; m.metal = 0; break;
        case K_WOOD: m.rough = 175; m.metal = 0; break;
        case K_STONE: case K_CONCRETE: m.rough = 225; m.metal = 0; break;
        default: m.rough = 190; m.metal = 0;
    }
    return m;
}
Rgb8 shadeC(Rgb8 c, f32 k) { return {(u8)mclamp(c.r * k, 0.0f, 255.0f), (u8)mclamp(c.g * k, 0.0f, 255.0f), (u8)mclamp(c.b * k, 0.0f, 255.0f)}; }

enum { ST_PLATE, ST_BLOCK, ST_DOLL };

struct Sec { f32 t, rx, rz, ox = 0, oz = 0; };

struct FB {
    const BodyMeasure& bm;
    const Skeleton& sk;
    const Vec3* J;
    f32 u;
    int lod;
    PolyMesh pm;
    Mesher add;
    u16 mMain = 0, mAccent = 0, mJoint = 0;
    int seg = 12, ball = 3;
    f32 sq = 2;

    FB(const BodyMeasure& b, int l) : bm(b), sk(*b.sk), J(b.sk->rest), u(b.u), lod(l) {}

    // 把 q（一個封閉的零件，材質編號和 pm 相同）接進來，整塊綁在一根骨頭上；面朝內的話翻過來
    void put(PolyMesh& q, int bone) {
        if (q.volume() < 0) q.flip();
        u32 v0 = (u32)pm.v.size(), f0 = (u32)pm.f.size();
        for (auto x : q.v) { x.s.one(bone); pm.v.push_back(x); }
        for (auto f : q.f) { for (int k = 0; k < f.n; k++) f.v[k] += v0; f.root += f0; pm.f.push_back(f); }
    }
    // 放樣：沿 a→b 的軸一圈一圈接起來。Sec.t 是軸上的比例，rx／rz 是斷面兩個方向的半徑（rz 朝 front），
    // sq＝方正度（2 是橢圓，越大越方）
    void loft(Vec3 a, Vec3 b, Vec3 front, const std::vector<Sec>& secs, int sg, f32 sqr, u16 mat, int bone) {
        Vec3 Y = b - a;
        f32 L = len(Y);
        Y = Y * (1 / mmax(L, 1e-6f));
        Vec3 Z = front - Y * dot(front, Y);
        Z = len2(Z) < 1e-8f ? perp(Y) : norm(Z);
        Vec3 X = cross(Y, Z);
        f32 e = 2.0f / sqr;
        std::vector<std::vector<Vec3>> rs(secs.size());
        for (size_t i = 0; i < secs.size(); i++) {
            const Sec& s = secs[i];
            for (int k = 0; k < sg; k++) {
                f32 an = (k + 0.5f) * TAU / sg;
                rs[i].push_back(a + Y * (s.t * L) + X * (s.ox + spow(mcos(an), e) * s.rx) + Z * (s.oz + spow(msin(an), e) * s.rz));
            }
        }
        PolyMesh q;
        q.rings(rs, PSkin(), mat, true, true, true);
        put(q, bone);
    }
    void sphere(Vec3 c, Vec3 r, u16 mat, int bone, int sg = -1) {
        PolyMesh q;
        q.sphere(c, r, sg < 0 ? ball : sg, mat);
        put(q, bone);
    }
    void box(Vec3 lo, Vec3 hi, u16 mat, int bone) {
        PolyMesh q;
        q.box(lo, hi, mat);
        put(q, bone);
    }
    // 管子：ctl 是控制點（Catmull-Rom），div 段
    void tube(const std::vector<Vec3>& ctl, int div, const std::function<f32(f32)>& rad, int sg, u16 mat, int bone, f32 squash = 1) {
        std::vector<Vec3> path;
        for (int i = 0; i <= div; i++) path.push_back(ctl.size() == 2 ? ctl[0] + (ctl[1] - ctl[0]) * ((f32)i / div) : spline(ctl, (f32)i / div));
        PolyMesh q;
        q.sweep(path, rad, sg, mat, true, true, squash);
        put(q, bone);
    }
};

struct Opt {
    int style = ST_PLATE;
    u8 kind = K_STEEL;
    Rgb8 color, accent, joint;
    bool hasGlow = false;
    u32 glow = 0;
    f32 glowPower = 5, bulk = 1, wear = 0.5f, dirt = 0.5f;
    u32 seed = 1;
    bool crest = true;
};

u32 rgbHex(Rgb8 c) { return (u32)c.r << 16 | (u32)c.g << 8 | c.b; }

// ── 機關人：一段一段的硬殼零件加球形關節 ──
void automaton(FB& F, const Opt& o) {
    const BodyMeasure& bm = F.bm;
    const Vec3* J = F.J;
    const f32 u = F.u, k = o.bulk;
    const int st = o.style, seg = F.seg;
    const bool fine = F.lod == 0, mid = F.lod <= 1;
    const u16 M = F.mMain, A = F.mAccent, Q = F.mJoint;
    auto mix = [](f32 a, f32 b, f32 t) { return a + (b - a) * t; };
    // 一段肢體的輪廓：兩端收口，style 決定中間的樣子
    auto limb = [&](f32 t0, f32 t1, f32 r0, f32 r1) {
        std::vector<Sec> s;
        f32 d = t1 - t0, rm = (r0 + r1) * 0.5f;
        if (st == ST_BLOCK) {
            s = {{t0, r0 * 1.06f, r0 * 1.06f}, {t0 + d * 0.5f, rm * 1.1f, rm * 1.1f}, {t1, r1 * 1.12f, r1 * 1.12f}};
        } else if (st == ST_DOLL) {
            s = {{t0, r0 * 0.62f, r0 * 0.62f}, {t0 + d * 0.12f, r0 * 0.95f, r0 * 0.95f}, {t0 + d * 0.38f, mix(r0, r1, 0.3f) * 1.08f, mix(r0, r1, 0.3f) * 1.08f},
                 {t0 + d * 0.7f, mix(r0, r1, 0.7f) * 1.0f, mix(r0, r1, 0.7f) * 1.0f}, {t0 + d * 0.92f, r1 * 0.86f, r1 * 0.86f}, {t1, r1 * 0.6f, r1 * 0.6f}};
        } else {
            s = {{t0, r0 * 0.84f, r0 * 0.84f}, {t0 + d * 0.07f, r0 * 1.1f, r0 * 1.1f}, {t0 + d * 0.5f, rm * 1.07f, rm * 1.07f}, {t1 - d * 0.07f, r1 * 1.08f, r1 * 1.08f}, {t1, r1 * 0.84f, r1 * 0.84f}};
        }
        return s;
    };
    const f32 jb = st == ST_DOLL ? 1.12f : st == ST_BLOCK ? 0.9f : 1.0f;     // 關節球的大小
    const u16 JM = st == ST_DOLL ? A : Q;

    // ── 軀幹 ──
    const f32 zc = J[B_HIPS].z;
    BodyMeasure::Trunk tp = bm.trunk(4.35f, 0.16f), tw = bm.trunk(3.45f, 0.16f), tc = bm.trunk(2.65f, 0.16f), ts = bm.trunk(2.2f, 0.12f);
    auto ts2 = [&](f32 t, const BodyMeasure::Trunk& m, f32 kx, f32 kz) {
        Sec s;
        s.t = t; s.rx = m.rx * kx * k; s.rz = (m.z1 - m.z0) * 0.5f * kz * k;
        s.oz = -((m.z0 + m.z1) * 0.5f - zc);          // 斷面的 Z 朝前（-z）
        return s;
    };
    auto vloft = [&](f32 y0, f32 y1, const std::vector<Sec>& s, f32 sqr, u16 mat, int bone) { F.loft(Vec3(0, y0, zc), Vec3(0, y1, zc), FRONT, s, seg, sqr, mat, bone); };
    const f32 tsq = st == ST_BLOCK ? 7.0f : st == ST_DOLL ? 2.0f : 2.7f;
    f32 yCr = bm.yS[5], yPt = bm.yS[4], yRb = bm.yS[3], yNk = bm.yS[2];
    // 骨盆
    if (st == ST_BLOCK) vloft(yCr + 0.01f * u, yPt + 0.008f * u, {ts2(0, tp, 0.5f, 0.7f), ts2(0.45f, tp, 0.8f, 0.9f), ts2(1.0f, tp, 0.9f, 0.96f)}, tsq, M, B_HIPS);
    else vloft(yCr - 0.012f * u, yPt + 0.008f * u, {ts2(0, tp, 0.42f, 0.66f), ts2(0.3f, tp, 0.93f, 0.98f), ts2(0.72f, tp, 1.05f, 1.06f), ts2(1.0f, tp, 0.97f, 1.0f)}, tsq, M, B_HIPS);
    if (mid) { f32 bk = st == ST_BLOCK ? 0.98f : 1.1f; vloft(yPt - 0.03f * u, yPt + 0.014f * u, {ts2(0, tp, bk, bk + 0.02f), ts2(1, tp, bk, bk + 0.02f)}, tsq, A, B_HIPS); }   // 腰帶
    // 腹部：三圈可以錯開的環
    {
        f32 h = (yRb - yPt) / 3, ov = 0.012f * u;
        const int bones[3] = {B_HIPS, B_SPINE, B_SPINE2};
        for (int i = 0; i < 3; i++) {
            f32 y0 = yPt + h * i - ov, y1 = yPt + h * (i + 1) + ov, f = (i + 0.5f) / 3;
            BodyMeasure::Trunk m{0, mix(tp.rx, tw.rx, 0.55f + 0.45f * msin(f * PI)), mix(tp.z0, tw.z0, 0.7f), mix(tp.z1, tw.z1, 0.7f)};
            vloft(y0, y1, {ts2(0, m, 0.84f, 0.84f), ts2(0.5f, m, 0.97f, 0.97f), ts2(1, m, 0.84f, 0.84f)}, st == ST_BLOCK ? 5.0f : 2.0f, st == ST_PLATE ? Q : M, bones[i]);
        }
    }
    // 胸
    {
        BodyMeasure::Trunk lo = tw;
        lo.rx = mix(tw.rx, tc.rx, 0.5f);
        vloft(yRb - 0.006f * u, yNk - 0.008f * u,
              {ts2(0, lo, 0.9f, 0.95f), ts2(0.1f, tc, 1.05f, 1.06f), ts2(0.45f, BodyMeasure::Trunk{0, mix(tc.rx, ts.rx, 0.6f), tc.z0, tc.z1}, 1.06f, 1.06f),
               ts2(0.76f, BodyMeasure::Trunk{0, ts.rx, mix(tc.z0, ts.z0, 0.5f), ts.z1}, 0.99f, 1.06f), ts2(0.92f, ts, 0.8f, 0.92f), ts2(1.0f, ts, 0.46f, 0.6f)},
              tsq, M, B_CHEST);
        if (mid) {
            // 領圈、背上的箱子
            f32 nr = bm.trunk(1.8f, 0.25f).rx * 1.55f;
            F.loft(Vec3(0, yNk - 0.03f * u, J[B_NECK].z), Vec3(0, yNk + 0.018f * u, J[B_NECK].z), FRONT, {{0, nr * 1.08f, nr * 1.02f}, {1, nr, nr * 0.95f}}, seg, 2, A, B_CHEST);
            if (st != ST_DOLL) {
                f32 y = mix(yRb, yNk, 0.56f), zb = mix(tc.z1, ts.z1, 0.5f) * k;
                F.loft(Vec3(0, y - 0.085f * u, zb + 0.012f * u), Vec3(0, y + 0.085f * u, zb + 0.012f * u), FRONT, {{0, 0.06f * u, 0.035f * u}, {0.15f, 0.085f * u, 0.045f * u}, {0.85f, 0.085f * u, 0.045f * u}, {1, 0.06f * u, 0.035f * u}}, 8, 6, st == ST_BLOCK ? M : Q, B_CHEST);
            }
        }
        // 胸口的核心：一圈邊框加發光的圓
        if (o.hasGlow && st != ST_DOLL) {
            f32 y = mix(yRb, yNk, 0.52f), zf = zc + (tc.z0 - zc) * 1.06f * k, r = 0.046f * u;
            if (mid) F.loft(Vec3(0, y, zf + 0.02f * u), Vec3(0, y, zf - 0.012f * u), UP, {{0, r * 1.45f, r * 1.45f}, {1, r * 1.3f, r * 1.3f}}, st == ST_BLOCK ? 4 : 10, st == ST_BLOCK ? 9.0f : 2.0f, A, B_CHEST);
            F.add.bone(B_CHEST).glow(o.glow, o.glowPower);
            F.add.push().move(0, y, zf - 0.0135f * u).rx(-PI / 2);
            if (st == ST_BLOCK) F.add.box(r * 1.5f, 0.004f * u, r * 1.5f, 0); else F.add.cyl(r, 0.004f * u, fine ? 14 : 8, 0);
            F.add.pop();
        }
    }
    // 脖子
    {
        f32 nr = bm.trunk(1.8f, 0.25f).rx * 0.86f;
        F.loft(J[B_NECK] - Vec3(0, 0.02f * u, 0), J[B_HEAD] + Vec3(0, 0.012f * u, 0), FRONT, {{0, nr * 0.9f, nr * 0.9f}, {0.5f, nr, nr}, {1, nr * 0.86f, nr * 0.86f}}, mmax(seg * 2 / 3, 5), 2, JM, B_NECK);
    }
    // 頭
    {
        f32 hu = bm.hu, y0 = bm.sk->chin.y - 0.012f * hu, y1 = bm.yS[0] + 0.02f * hu, H = y1 - y0;
        f32 hk = st == ST_BLOCK ? 0.98f : st == ST_DOLL ? 1.0f : 1.1f;
        f32 rx = 0.35f * hu * hk, rz = 0.44f * hu * hk;
        Vec3 a(0, y0, bm.headC.z), b(0, y1, bm.headC.z);
        std::vector<Sec> hs;
        f32 hsq;
        if (st == ST_BLOCK) { hs = {{0.06f, rx * 0.86f, rz * 0.8f}, {0.5f, rx * 1.02f, rz * 0.94f}, {1.0f, rx * 0.94f, rz * 0.86f}}; hsq = 7; }
        else if (st == ST_DOLL) { hs = {{0, rx * 0.3f, rz * 0.3f}, {0.07f, rx * 0.62f, rz * 0.6f}, {0.25f, rx * 0.9f, rz * 0.84f}, {0.5f, rx * 1.0f, rz * 0.95f}, {0.75f, rx * 0.92f, rz * 0.9f}, {0.92f, rx * 0.62f, rz * 0.62f}, {1.0f, rx * 0.26f, rz * 0.26f}}; hsq = 2; }
        else { hs = {{0, rx * 0.6f, rz * 0.66f}, {0.1f, rx * 0.8f, rz * 0.84f}, {0.3f, rx * 0.98f, rz * 0.98f}, {0.55f, rx * 1.03f, rz * 1.02f}, {0.8f, rx * 0.96f, rz * 0.96f}, {0.93f, rx * 0.72f, rz * 0.74f}, {1.0f, rx * 0.34f, rz * 0.36f}}; hsq = 2.5f; }
        F.loft(a, b, FRONT, hs, st == ST_BLOCK ? seg : mmax(seg, 8), hsq, M, B_HEAD);
        // 眼睛：沿著頭盔表面的一條發光帶（plate）或兩個方塊（block）
        auto radAt = [&](f32 t, f32& ax, f32& az) {
            for (size_t i = 0; i + 1 < hs.size(); i++) if (t <= hs[i + 1].t || i + 2 == hs.size()) {
                f32 f = msat((t - hs[i].t) / (hs[i + 1].t - hs[i].t));
                ax = mix(hs[i].rx, hs[i + 1].rx, f); az = mix(hs[i].rz, hs[i + 1].rz, f);
                return;
            }
        };
        auto strip = [&](f32 yc, f32 hh, f32 a0, f32 a1, f32 lift, int n) {
            f32 e = 2.0f / hsq;
            std::vector<u32> lo, hi;
            for (int i = 0; i <= n; i++) {
                f32 an = mix(a0, a1, (f32)i / n);
                for (int r = 0; r < 2; r++) {
                    f32 y = yc + (r ? hh : -hh), ax = rx, az = rz;
                    radAt((y - y0) / H, ax, az);
                    // 斷面的 X 是 -x（見 loft），Z 朝前
                    Vec3 d(-spow(mcos(an), e) * ax, 0, -spow(msin(an), e) * az);
                    Vec3 p = Vec3(0, y, bm.headC.z) + d * lift, nn = norm(Vec3(d.x / (ax * ax), 0, d.z / (az * az)));
                    (r ? hi : lo).push_back(F.add.v(p, nn));
                }
            }
            for (int i = 0; i < n; i++) {
                // 從外面看要逆時針：角度增加的方向是 -x → 前 → +x，先試一個順序，方向不對就換
                Vec3 p0 = F.add.out.v[lo[i]].p, p1 = F.add.out.v[lo[i + 1]].p, p2 = F.add.out.v[hi[i]].p;
                Vec3 nn = cross(p1 - p0, p2 - p0), outw = p0 - Vec3(0, p0.y, bm.headC.z);
                if (dot(nn, outw) > 0) F.add.quad(lo[i], lo[i + 1], hi[i + 1], hi[i]); else F.add.quad(lo[i], hi[i], hi[i + 1], lo[i + 1]);
            }
        };
        f32 ey = bm.sk->eye.y;
        F.add.bone(B_HEAD);
        if (st == ST_PLATE) {
            F.add.col(shadeC(o.joint, 0.6f)).mat(K_PLAIN, 0.9f);
            strip(ey, 0.062f * hu, 16 * DEG, 164 * DEG, 1.012f, fine ? 14 : 8);
            if (o.hasGlow) { F.add.glow(o.glow, o.glowPower); strip(ey, 0.026f * hu, 28 * DEG, 152 * DEG, 1.022f, fine ? 12 : 6); }
            if (o.crest && mid) {
                f32 yt = y0 + H * 0.93f;
                F.loft(Vec3(0, yt, bm.headC.z - rz * 0.78f), Vec3(0, yt, bm.headC.z + rz * 0.86f), UP, {{0, 0.007f * u, 0.012f * u, 0, -0.01f * u}, {0.22f, 0.009f * u, 0.036f * u, 0, 0.02f * u}, {0.62f, 0.009f * u, 0.042f * u, 0, 0.03f * u}, {1.0f, 0.007f * u, 0.016f * u, 0, -0.012f * u}}, 4, 3, A, B_HEAD);
            }
        } else if (st == ST_BLOCK) {
            if (o.hasGlow) { F.add.glow(o.glow, o.glowPower); strip(ey, 0.04f * hu, 50 * DEG, 76 * DEG, 1.01f, 2); strip(ey, 0.04f * hu, 104 * DEG, 130 * DEG, 1.01f, 2); }
        } else {
            F.add.col(shadeC(o.joint, 0.5f)).mat(K_GLOSS, 0.3f);
            if (o.hasGlow) F.add.glow(o.glow, o.glowPower);
            strip(ey, 0.03f * hu, 60 * DEG, 74 * DEG, 1.012f, 3); strip(ey, 0.03f * hu, 106 * DEG, 120 * DEG, 1.012f, 3);
        }
    }
    // ── 手臂、腿 ──
    for (int sd = 0; sd < 2; sd++) {
        int c = 1 + sd, UA = sd ? B_UARM_R : B_UARM_L, FA = UA + 1, HA = UA + 3;
        Vec3 Sh = J[UA], El = J[FA], Wr = J[HA];
        f32 ru0 = bm.limbR(c, 0.3f) * k, ru1 = bm.limbR(c, 0.85f) * k, rf0 = bm.limbR(c, 1.25f) * k, rf1 = bm.limbR(c, 1.85f) * k;
        f32 lsq = st == ST_BLOCK ? 6.0f : 2.0f;
        F.sphere(Sh, Vec3(ru0 * (st == ST_DOLL ? 1.12f : 1.34f)), st == ST_DOLL ? A : M, UA);
        F.loft(Sh, El, FRONT, limb(0.2f, 0.9f, ru0, ru1), seg, lsq, M, UA);
        if (mid) F.sphere(El, Vec3(ru1 * 1.0f * jb), JM, FA);
        std::vector<Sec> fs = limb(0.1f, 0.93f, rf0, rf1 * 1.25f);
        F.loft(El, Wr, FRONT, fs, seg, lsq, M, FA);
        if (mid && st == ST_PLATE) F.loft(El, Wr, FRONT, {{0.76f, rf1 * 1.5f, rf1 * 1.5f}, {0.86f, rf1 * 1.5f, rf1 * 1.5f}}, seg, 2, A, FA);
        if (mid) F.sphere(Wr, Vec3(rf1 * 0.98f * jb), JM, HA);

        int cl = 3 + sd, TH = sd ? B_THIGH_R : B_THIGH_L, SH = TH + 1, FT = TH + 2, TO = TH + 3;
        Vec3 Hp = J[TH], Kn = J[SH], An = J[FT];
        f32 rt0 = bm.limbR(cl, 0.3f) * k, rt1 = bm.limbR(cl, 0.88f) * k, rs0 = bm.limbR(cl, 1.3f) * k, rs1 = bm.limbR(cl, 1.85f) * k;
        if (mid) F.sphere(Hp, Vec3(rt0 * 0.98f * jb), JM, TH);
        F.loft(Hp, Kn, FRONT, limb(0.15f, 0.92f, rt0, rt1), seg, lsq, M, TH);
        if (mid) F.sphere(Kn, Vec3(rt1 * 1.0f * jb), JM, SH);
        if (mid && st == ST_PLATE) F.sphere(Kn + FRONT * (rt1 * 0.72f), Vec3(rt1 * 0.66f, rt1 * 0.84f, rt1 * 0.46f), A, SH, 2);
        F.loft(Kn, An, FRONT, limb(0.1f, 0.94f, rs0, rs1 * 1.2f), seg, lsq, M, SH);
        if (mid) F.sphere(An, Vec3(rs1 * 1.0f * jb), JM, FT);
        // 腳掌：腳跟到腳趾關節一塊、腳尖一塊（會跟著腳趾的骨頭翹起來）
        Vec3 lo, hi;
        bm.footBox(sd, lo, hi);
        f32 cx = (lo.x + hi.x) * 0.5f, w = (hi.x - lo.x) * 0.5f * 1.1f * mmax(k, 1.0f), zH = hi.z + 0.006f * u, zJ = J[TO].z, zT = lo.z - 0.008f * u;
        f32 hA = mmax(An.y, 0.03f * u), fsq = st == ST_DOLL ? 2.4f : 3.6f;
        F.loft(Vec3(cx, 0, zH), Vec3(cx, 0, zJ), UP, {{0, w * 0.7f, hA * 0.3f, 0, hA * 0.3f}, {0.14f, w * 0.9f, hA * 0.44f, 0, hA * 0.44f}, {0.5f, w, hA * 0.56f, 0, hA * 0.56f}, {1.0f, w * 1.03f, hA * 0.36f, 0, hA * 0.36f}}, mmax(seg * 2 / 3, 6), fsq, M, FT);
        F.loft(Vec3(cx, 0, zJ), Vec3(cx, 0, zT), UP, {{0, w * 1.03f, hA * 0.36f, 0, hA * 0.36f}, {0.55f, w * 0.96f, hA * 0.32f, 0, hA * 0.32f}, {1.0f, w * 0.62f, hA * 0.2f, 0, hA * 0.2f}}, mmax(seg * 2 / 3, 6), fsq, st == ST_PLATE ? A : M, TO);
    }
}

// ── 骷髏 ──
void skeletonForm(FB& F, const Opt& o) {
    const BodyMeasure& bm = F.bm;
    const Skeleton& sk = F.sk;
    const Vec3* J = F.J;
    const f32 u = F.u, hu = bm.hu, k = o.bulk;
    const int lod = F.lod;
    const bool fine = lod == 0, mid = lod <= 1;
    const u16 M = F.mMain;
    const int ts = fine ? 6 : mid ? 4 : 3;           // 管子斷面的邊數
    const f32 zc = J[B_HIPS].z;
    Rgb8 bone = o.color, dark = shadeC(o.color, 0.12f);
    auto knob = [&](Vec3 c, Vec3 r, int b) { if (mid) F.sphere(c, r, M, b, fine ? 2 : 1); };
    // 長骨：兩端粗、中間細
    auto longBone = [&](Vec3 a, Vec3 b, f32 r, f32 e0, f32 e1, int bn, int div = 6) {
        if (!mid) div = 2; else if (!fine) div = mmax(div * 2 / 3, 3);
        F.tube({a, b}, div, [=](f32 t) { return r * (1 + e0 * mexp(-(t * t) / 0.012f) + e1 * mexp(-((1 - t) * (1 - t)) / 0.012f)); }, ts, M, bn);
    };

    // 頭骨：距離場。座標用「頭的單位」：下巴 y=0、頭頂 y=1、臉朝 -z
    {
        Vec3 hc(0, sk.chin.y, bm.headC.z);
        auto f = [&](Vec3 p) {
            Vec3 q = (p - hc) * (1 / hu);
            Vec3 m(mabs(q.x), q.y, q.z);
            f32 d = sd::ell(q, Vec3(0, 0.625f, 0.05f), Vec3(0.322f, 0.345f, 0.375f));
            d = sd::uni(d, sd::ell(q, Vec3(0, 0.47f, -0.17f), Vec3(0.265f, 0.2f, 0.215f)), 0.08f);
            d = sd::uni(d, sd::ell(m, Vec3(0.195f, 0.385f, -0.2f), Vec3(0.1f, 0.065f, 0.14f)), 0.05f);
            d = sd::uni(d, sd::box(q, Vec3(0, 0.265f, -0.235f), Vec3(0.145f, 0.07f, 0.125f), 0.05f), 0.05f);
            d = sd::sub(d, sd::ell(q, Vec3(0, 0.2f, 0.17f), Vec3(0.25f, 0.17f, 0.21f)), 0.06f);        // 頭骨底下往內凹
            d = sd::uni(d, sd::box(q, Vec3(0, 0.168f, -0.228f), Vec3(0.128f, 0.04f, 0.115f), 0.02f), 0.01f);  // 牙齒
            f32 jaw = sd::box(q, Vec3(0, 0.075f, -0.19f), Vec3(0.165f, 0.06f, 0.155f), 0.05f);
            jaw = sd::sub(jaw, sd::box(q, Vec3(0, 0.1f, -0.1f), Vec3(0.1f, 0.09f, 0.16f), 0.03f), 0.03f);  // 下顎是一圈馬蹄形
            jaw = sd::uni(jaw, sd::cap(m, Vec3(0.18f, 0.07f, -0.06f), Vec3(0.2f, 0.36f, -0.01f), 0.045f, 0.035f), 0.03f);
            d = sd::uni(d, jaw, 0.012f);
            d = sd::sub(d, sd::ball(m, Vec3(0.125f, 0.515f, -0.36f), 0.1f), 0.03f);                      // 眼窩
            d = sd::sub(d, sd::ell(q, Vec3(0, 0.365f, -0.4f), Vec3(0.045f, 0.085f, 0.09f)), 0.02f);     // 鼻孔
            d = sd::sub(d, sd::ell(m, Vec3(0.345f, 0.46f, -0.12f), Vec3(0.07f, 0.1f, 0.13f)), 0.05f);   // 太陽穴
            return d * hu;
        };
        MeshSdfOpt so;
        so.color = [&](Vec3 p, Vec3) {
            Vec3 q = (p - hc) * (1 / hu);
            Vec3 m(mabs(q.x), q.y, q.z);
            if (len(m - Vec3(0.125f, 0.515f, -0.36f)) < 0.092f) return dark;
            if (sd::ell(q, Vec3(0, 0.365f, -0.4f), Vec3(0.045f, 0.085f, 0.09f)) < 0.012f) return dark;
            if (q.y > 0.118f && q.y < 0.215f && q.z < -0.2f && m.x < 0.145f) {
                if (mabs(q.y - 0.166f) < 0.009f) return dark;
                if (fine && mfract(q.x / 0.04f + 0.5f) < 0.16f) return shadeC(bone, 0.4f);
                return shadeC(bone, 1.08f);
            }
            return bone;
        };
        F.add.bone(B_HEAD).col(bone).mat(K_PLAIN, 0.72f);
        f32 step = hu * (fine ? (bm.detail >= 2 ? 0.032f : 0.042f) : mid ? 0.075f : 0.13f);
        F.add.sdf(f, hc + Vec3(-0.4f, -0.04f, -0.46f) * hu, hc + Vec3(0.4f, 1.02f, 0.46f) * hu, step, so);
        if (o.hasGlow) {
            F.add.glow(o.glow, o.glowPower);
            for (int sx = -1; sx <= 1; sx += 2) F.add.push().move(hc + Vec3(sx * 0.125f, 0.515f, -0.3f) * hu).ball(0.034f * hu, -1, -1, 6, 4).pop();
        }
    }
    // 脊椎：一節一節（遠的時候是一根管子）
    auto spineBone = [&](f32 y) { return y < J[B_SPINE].y ? B_HIPS : y < J[B_SPINE2].y ? B_SPINE : y < J[B_CHEST].y ? B_SPINE2 : y < J[B_NECK].y ? B_CHEST : y < J[B_HEAD].y ? B_NECK : B_HEAD; };
    BodyMeasure::Trunk tc = bm.trunk(2.65f, 0.16f), tw = bm.trunk(3.45f, 0.16f), tp = bm.trunk(4.35f, 0.16f);
    f32 yTop = bm.yS[2] - 0.05f * u, yBot = bm.yS[3] + 0.012f * u;
    std::vector<Vec3> sp = {Vec3(0, J[B_HIPS].y + 0.02f * u, tp.z1 - 0.045f * u), Vec3(0, J[B_SPINE].y, tw.z1 - 0.03f * u), Vec3(0, J[B_CHEST].y, tw.z1 - 0.03f * u),
                            Vec3(0, (yTop + yBot) * 0.5f, tc.z1 - 0.038f * u), Vec3(0, yTop, tc.z1 - 0.045f * u), Vec3(0, J[B_NECK].y + 0.01f * u, J[B_NECK].z + 0.026f * u), Vec3(0, J[B_HEAD].y + 0.02f * u, J[B_HEAD].z + 0.03f * u)};
    {
        f32 total = 0;
        for (size_t i = 1; i < sp.size(); i++) total += len(sp[i] - sp[i - 1]);
        if (fine) {
            int n = mmax((int)(total / (0.032f * u)), 4);
            for (int i = 0; i <= n; i++) {
                Vec3 c = spline(sp, (f32)i / n);
                f32 r = 0.019f * u * (1.1f - 0.35f * (f32)i / n) * k;
                F.sphere(c, Vec3(r, 0.0115f * u, r), M, spineBone(c.y), 1);
                if (i % 2 == 0 && i < n - 2) F.box(c + Vec3(-0.004f * u, -0.006f * u, r * 0.6f), c + Vec3(0.004f * u, 0.005f * u, r + 0.018f * u), M, spineBone(c.y));   // 棘突
            }
        }
        // 中間貫穿的一根（細的時候是椎間盤，遠的時候就是整條脊椎）
        int n = fine ? 12 : mid ? 8 : 4;
        for (int i = 0; i < n; i++) {
            Vec3 a = spline(sp, (f32)i / n), b = spline(sp, (f32)(i + 1) / n);
            F.tube({a, b}, 1, [&](f32) { return (fine ? 0.011f : 0.016f) * u * k; }, mid ? 5 : 3, M, spineBone((a.y + b.y) * 0.5f));
        }
    }
    // 肋骨與胸骨
    {
        int N = fine ? 7 : mid ? 5 : 3;
        f32 Rx = tc.rx * 0.93f, zb = tc.z1 - 0.04f * u, zf = tc.z0 * 0.9f + zc * 0.1f + 0.012f * u, zm = (zb + zf) * 0.5f, zr = (zb - zf) * 0.5f;
        for (int i = 0; i < N; i++) {
            f32 f = N > 1 ? (f32)i / (N - 1) : 0;
            f32 y = mlerp(yTop, yBot, f), a = Rx * (0.6f + 0.4f * msmooth(0, 0.55f, f) - 0.05f * msmooth(0.75f, 1, f));
            f32 end = mlerp(170, 112, msmooth(0.5f, 1, f)) * DEG, drop = mlerp(0.04f, 0.075f, f) * u;
            int div = fine ? 9 : mid ? 6 : 3;
            for (int sx = -1; sx <= 1; sx += 2) {
                std::vector<Vec3> path;
                for (int q = 0; q <= div; q++) {
                    f32 ph = end * q / div;
                    path.push_back(Vec3(sx * a * mpow(msin(ph), 0.85f), y - drop * (1 - mcos(ph)) * 0.5f, zm + zr * mcos(ph)));
                }
                PolyMesh q;
                f32 rr = (fine ? 0.0085f : 0.011f) * u * k;
                q.sweep(path, [=](f32 t) { return rr * (1 - 0.25f * t); }, mid ? 4 : 3, M, true, true, 1);
                F.put(q, B_CHEST);
            }
        }
        f32 sb = mlerp(yTop, yBot, 0.6f);
        F.box(Vec3(-0.02f * u, sb, zf - 0.006f * u), Vec3(0.02f * u, yTop + 0.02f * u, zf + 0.008f * u), M, B_CHEST);
        // 鎖骨、肩胛骨
        for (int sd = 0; sd < 2; sd++) {
            f32 sx = sd ? 1.0f : -1.0f;
            int CL = sd ? B_CLAV_R : B_CLAV_L, UA = sd ? B_UARM_R : B_UARM_L;
            Vec3 a(sx * 0.02f * u, yTop + 0.03f * u, zf + 0.004f * u), b = J[UA] + Vec3(-sx * 0.012f * u, 0.022f * u, -0.012f * u);
            F.tube({a, (a + b) * 0.5f + Vec3(0, 0.012f * u, -0.018f * u), b}, mid ? 4 : 2, [&](f32) { return 0.0095f * u * k; }, mid ? 5 : 3, M, CL);
            if (mid) {
                Vec3 c = J[UA] + Vec3(-sx * 0.05f * u, -0.05f * u, zb - J[UA].z + 0.02f * u);
                F.loft(c + Vec3(0, -0.075f * u, 0), c + Vec3(0, 0.07f * u, 0), Vec3(0, 0, 1), {{0, 0.012f * u, 0.006f * u}, {0.45f, 0.045f * u, 0.007f * u}, {0.85f, 0.058f * u, 0.007f * u}, {1, 0.04f * u, 0.006f * u}}, 4, 3, M, CL);
            }
        }
    }
    // 骨盆：距離場
    {
        Vec3 c0(0, J[B_HIPS].y, zc);
        f32 W = tp.rx * 0.9f;
        auto f = [&](Vec3 p) {
            Vec3 q = p - c0;
            Vec3 m(mabs(q.x), q.y, q.z);
            f32 d = sd::ell(m, Vec3(0.6f * W, 0.04f * u, 0.02f * u), Vec3(0.42f * W, 0.08f * u, 0.085f * u));
            d = sd::sub(d, sd::ell(q, Vec3(0, 0.09f * u, -0.008f * u), Vec3(0.8f * W, 0.11f * u, 0.088f * u)), 0.02f * u);
            d = sd::uni(d, sd::cap(q, Vec3(0, 0.06f * u, 0.078f * u), Vec3(0, -0.055f * u, 0.095f * u), 0.036f * u, 0.014f * u), 0.03f * u);
            d = sd::uni(d, sd::cap(m, Vec3(0.62f * W, -0.015f * u, 0.005f * u), Vec3(0.27f * W, -0.1f * u, 0.012f * u), 0.025f * u, 0.02f * u), 0.025f * u);
            d = sd::uni(d, sd::cap(m, Vec3(0.27f * W, -0.1f * u, 0.012f * u), Vec3(0, -0.082f * u, -0.055f * u), 0.02f * u, 0.022f * u), 0.02f * u);
            d = sd::uni(d, sd::cap(m, Vec3(0.6f * W, 0.0f, -0.045f * u), Vec3(0, -0.082f * u, -0.055f * u), 0.019f * u, 0.022f * u), 0.02f * u);
            return d;
        };
        F.add.bone(B_HIPS).col(bone).mat(K_PLAIN, 0.72f);
        f32 step = u * (fine ? 0.011f : mid ? 0.022f : 0.036f);
        F.add.sdf(f, c0 + Vec3(-W * 1.1f - 0.02f * u, -0.14f * u, -0.1f * u), c0 + Vec3(W * 1.1f + 0.02f * u, 0.14f * u, 0.13f * u), step);
    }
    // 四肢
    for (int sd = 0; sd < 2; sd++) {
        f32 sx = sd ? 1.0f : -1.0f;
        int c = 1 + sd, UA = sd ? B_UARM_R : B_UARM_L, FA = UA + 1, HA = UA + 3;
        Vec3 Sh = J[UA], El = J[FA], Wr = J[HA], hinge = sk.armHinge[sd], ad = norm(Wr - El);
        f32 ru = bm.limbR(c, 0.5f) * k, rf = bm.limbR(c, 1.3f) * k;
        knob(Sh, Vec3(ru * 0.5f), UA);
        longBone(Sh, El, ru * 0.26f, 0.5f, 0.9f, UA);
        Vec3 off = norm(hinge - ad * dot(hinge, ad)) * (rf * 0.36f);
        longBone(El + off, Wr + off * 0.8f, rf * 0.2f, 0.9f, 0.5f, FA, 5);
        longBone(El - off * 0.6f, Wr - off * 0.8f, rf * 0.17f, 0.5f, 0.8f, FA, 5);
        // 手：腕骨一團，手指捲著握住東西
        {
            f32 hk = bm.handK;
            Vec3 og = sk.grip[sd], fw = sk.armDir[sd], pmv = bm.palm[sd], th(0, 0, -1);
            auto T = [&](f32 x, f32 y, f32 z) { return og + fw * ((x - 0.085f) * hk) + pmv * (-(y + 0.028f) * hk) + th * ((z - 0.004f) * hk); };
            F.sphere(T(-0.022f, 0.0f, 0.0f), Vec3(0.03f * hk), M, HA, mid ? 1 : 1);
            if (mid) {
                const f32 fz[4] = {-0.045f, -0.017f, 0.011f, 0.038f};
                for (int i = 0; i < 4; i++) {
                    f32 z = fz[i], l = i == 0 || i == 3 ? 0.92f : 1.0f;
                    F.tube({T(0.0f, 0.016f, z * 0.6f), T(0.092f * l, 0.024f, z), T(0.132f * l, 0.0f, z), T(0.13f * l, -0.04f, z), T(0.1f * l, -0.07f, z), T(0.064f, -0.064f, z)}, fine ? 7 : 4,
                           [=](f32 t) { return hk * (0.0085f - 0.003f * t) * (1 + 0.25f * mabs(msin(t * PI * 3.5f))); }, fine ? 4 : 3, M, HA);
                }
                F.tube({T(0.0f, 0.0f, 0.03f), T(0.036f, -0.024f, 0.06f), T(0.07f, -0.056f, 0.058f), T(0.092f, -0.078f, 0.042f)}, fine ? 4 : 3, [=](f32 t) { return hk * (0.0095f - 0.003f * t); }, fine ? 4 : 3, M, HA);
            } else F.sphere(T(0.08f, -0.02f, 0.0f), Vec3(0.042f * hk), M, HA, 1);
        }

        int cl = 3 + sd, TH = sd ? B_THIGH_R : B_THIGH_L, SH = TH + 1, FT = TH + 2, TO = TH + 3;
        Vec3 Hp = J[TH], Kn = J[SH], An = J[FT];
        f32 rt = bm.limbR(cl, 0.5f) * k, rs = bm.limbR(cl, 1.3f) * k;
        knob(Hp, Vec3(rt * 0.36f), TH);
        // 股骨：從髖關節先往外側拐出去（股骨頸），再往下到膝蓋
        {
            Vec3 tro = Hp + Vec3(sx * rt * 0.55f, -rt * 0.25f, 0);
            F.tube({Hp, tro}, 1, [&](f32) { return rt * 0.2f; }, ts, M, TH);
            longBone(tro + Vec3(0, rt * 0.12f, 0), Kn, rt * 0.22f, 0.45f, 1.0f, TH, 7);
        }
        if (mid) F.sphere(Kn + FRONT * (rt * 0.42f) + Vec3(0, rt * 0.1f, 0), Vec3(rt * 0.26f, rt * 0.3f, rt * 0.16f), M, SH, 1);    // 髕骨
        longBone(Kn + Vec3(-sx * rs * 0.1f, 0, 0), An + Vec3(-sx * rs * 0.08f, 0, 0), rs * 0.27f, 1.0f, 0.55f, SH, 7);
        if (mid) longBone(Kn + Vec3(sx * rs * 0.46f, -rs * 0.3f, rs * 0.2f), An + Vec3(sx * rs * 0.4f, 0.005f * u, rs * 0.1f), rs * 0.1f, 0.6f, 0.9f, SH, 4);
        // 腳
        Vec3 lo, hi;
        bm.footBox(sd, lo, hi);
        f32 cx = (lo.x + hi.x) * 0.5f, w = (hi.x - lo.x) * 0.5f, zJ = J[TO].z, zT = lo.z, zH = hi.z;
        F.sphere(Vec3(cx, An.y * 0.42f, mlerp(An.z, zH, 0.55f)), Vec3(w * 0.52f, An.y * 0.42f, (zH - An.z) * 0.62f), M, FT, mid ? 2 : 1);        // 跟骨
        knob(An + Vec3(0, -An.y * 0.1f, -0.01f * u), Vec3(w * 0.55f, An.y * 0.4f, w * 0.6f), FT);
        int toes = mid ? 5 : 0;
        for (int i = 0; i < toes; i++) {
            f32 f = (i - 2) * 0.42f * (sd ? -1.0f : 1.0f);      // 大拇趾在內側
            f32 len1 = 1 - 0.1f * mabs((f32)i - 1), x1 = cx + f * w, r = (i == 4 ? 0.0115f : 0.0085f) * u * bm.sh.hands;
            Vec3 a(cx + f * w * 0.45f, An.y * 0.62f, An.z - 0.03f * u), b(x1, 0.016f * u, zJ), tip(x1 * 1.0f, 0.01f * u, mlerp(zJ, zT, len1));
            F.tube({a, b}, fine ? 3 : 1, [=](f32 t) { return r * (1 + 0.5f * t * t); }, fine ? 4 : 3, M, FT);
            F.tube({b, tip}, fine ? 2 : 1, [=](f32 t) { return r * (1.1f - 0.4f * t); }, fine ? 4 : 3, M, TO);
        }
        if (!toes) {
            F.loft(Vec3(cx, 0, An.z - 0.02f * u), Vec3(cx, 0, zT), UP, {{0, w * 0.5f, An.y * 0.3f, 0, An.y * 0.32f}, {1, w * 0.9f, 0.012f * u, 0, 0.012f * u}}, 4, 3, M, FT);
        }
    }
}

bool parseOpt(const Json& form, const std::string& type, Opt& o, std::string* err) {
    std::string style = form.str("style", type == "automaton" ? "plate" : "");
    u32 color, accent, joint, glow = 0;
    bool hasGlow = false;
    if (type == "skeleton") {
        o.kind = K_PLAIN; color = 0xd6c9aa; accent = 0xc2b594; joint = 0x2c2620; o.wear = 0.2f; o.dirt = 0.9f;
    } else if (style == "plate") {
        o.style = ST_PLATE; o.kind = K_STEEL; color = 0x8f97a3; accent = 0xc8a24a; joint = 0x2c2e33; glow = 0x7fd8ff; hasGlow = true;
    } else if (style == "block") {
        o.style = ST_BLOCK; o.kind = K_STONE; color = 0x85817a; accent = 0x6a665f; joint = 0x2f2c29; glow = 0xffa63a; hasGlow = true; o.bulk = 1.15f; o.wear = 0.6f; o.dirt = 0.8f;
    } else if (style == "doll") {
        o.style = ST_DOLL; o.kind = K_WOOD; color = 0xc49a66; accent = 0x8a5c36; joint = 0x4a3220; o.bulk = 0.94f; o.wear = 0.3f; o.dirt = 0.4f;
    } else {
        if (err) *err = "機關人的 style「" + style + "」不認得。可以用的：plate（板甲）、block（方塊魔像）、doll（木偶）";
        return false;
    }
    if (form.has("material")) {
        int kd = kindByName(form["material"].str().c_str());
        if (kd < 0) { if (err) *err = "form 的 material「" + form["material"].str() + "」不認得"; return false; }
        o.kind = (u8)kd;
    }
    o.color = form.color("color", hexrgb(color));
    o.accent = form.color("accent", hexrgb(accent));
    o.joint = form.color("joint", hexrgb(joint));
    if (form.has("glow")) {
        const Json& g = form["glow"];
        if (g.isStr()) { hasGlow = true; glow = rgbHex(form.color("glow", hexrgb(glow))); } else hasGlow = g.boolean() && glow != 0;
    }
    o.hasGlow = hasGlow; o.glow = glow;
    o.glowPower = mclamp(form.f("glowPower", 5), 0.0f, 16.0f);
    o.bulk = mclamp(form.f("bulk", o.bulk), 0.6f, 1.6f);
    o.wear = msat(form.f("wear", o.wear));
    o.dirt = msat(form.f("dirt", o.dirt));
    o.seed = (u32)form.i("seed", 1);
    o.crest = form.boolean("crest", true);
    return true;
}

}  // namespace

const char* formNames() { return "human（預設：穿衣服的人）、automaton（機關人；style: plate／block／doll）、skeleton（骷髏）"; }
bool formUsesFist(const Json& form) { return form.str("type", "") == "automaton"; }
PMat formFistMat(const Json& form) {
    Opt o;
    if (!parseOpt(form, form.str("type", ""), o, nullptr)) return PMat();
    bool metal = o.kind == K_STEEL || o.kind == K_GOLD || o.kind == K_RUST || o.kind == K_CHAIN;
    PMat m = o.style == ST_PLATE ? fmat(metal ? (u8)K_STEEL : o.kind, o.joint, 180) : o.style == ST_DOLL ? fmat(o.kind, o.accent, 180) : fmat(o.kind, shadeC(o.color, 0.82f), 180);
    if (o.style == ST_PLATE && metal) m.rough = 150;
    return m;
}

bool buildForm(const Json& form, const BodyMeasure& bm, int lod, Mesh& out, std::string* err) {
    std::string type = form.str("type", "");
    Opt o;
    if (!parseOpt(form, type, o, err)) return false;
    FB F(bm, lod);
    const bool crowd = bm.detail == 0;
    f32 hard = type == "skeleton" ? (crowd ? 62.0f : 180.0f) : 38.0f;
    PMat mm = fmat(o.kind, o.color, hard);
    if (form.has("rough")) mm.rough = (u8)(msat(form["rough"].f()) * 255);
    if (form.has("metal")) mm.metal = (u8)(msat(form["metal"].f()) * 255);
    bool metal = mm.metal > 128;
    PMat am = fmat(form.has("accentMaterial") && kindByName(form["accentMaterial"].str().c_str()) >= 0 ? (u8)kindByName(form["accentMaterial"].str().c_str()) : metal ? (u8)K_GOLD : o.kind, o.accent, hard);
    PMat jm = fmat(metal ? (u8)K_STEEL : o.kind, o.joint, hard);
    if (metal) jm.rough = 150;
    F.mMain = F.pm.mat(mm); F.mAccent = F.pm.mat(am); F.mJoint = F.pm.mat(jm);
    if (type == "skeleton") {
        skeletonForm(F, o);
        if (lod == 0 && bm.detail >= 2) F.pm.subdivide(1);
    } else {
        // 斷面的邊數：近的圓一點，遠的省
        const bool boxy = o.style == ST_BLOCK;
        F.seg = boxy ? (lod == 2 ? 4 : 8) : lod == 0 ? (bm.detail >= 2 ? 16 : 12) : lod == 1 ? 8 : 5;
        F.ball = lod == 0 ? (bm.detail >= 2 ? 4 : 3) : 2;
        automaton(F, o);
        if (lod == 0) { F.pm.bevel(0.0055f * bm.u * (boxy ? 1.6f : 1.0f), 52); F.pm.normalWeight = 2; }
    }
    if (lod <= 1 && (o.wear > 0 || o.dirt > 0)) F.pm.weather(o.wear * 0.5f, o.dirt * 0.5f, 6.0f / bm.u, o.seed);
    Mesh m;
    F.pm.toMesh(m);
    m.append(F.add.out);
    if (lod <= 1) bakeAo(m, lod == 0 && !crowd ? 48 : 24, 0.22f * bm.u, type == "skeleton" ? 0.9f : 0.8f);
    out.append(m);
    return true;
}

}  // namespace mo
