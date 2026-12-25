#include "body.h"

#include <string.h>

namespace mo {

namespace {
enum Part : u8 { P_HEAD, P_NECK, P_CHEST, P_WAIST, P_PELVIS, P_SHOULDER, P_UARM, P_FARM, P_HAND, P_THIGH, P_SHIN, P_FOOT, P_EXTRA, P_COUNT };
const char* const PART_NAME[P_COUNT] = {"head", "neck", "chest", "waist", "pelvis", "shoulder", "upperArm", "foreArm", "hand", "thigh", "shin", "foot", "extra"};

struct Prim {
    u8 type = 0;              // 0 兩端粗細不同的膠囊、1 橢球
    u8 part = P_EXTRA, side = 2;
    Vec3 a, b;
    f32 ra = 0.05f, rb = 0.05f;
    Vec3 r{0.05f, 0.05f, 0.05f};
    u8 bone = 0, prev = 255, next = 255;
    f32 k = 0.03f;
    u8 skin = 0;              // 0 沿軸在 prev/bone/next 之間混合、1 依高度分給脊椎、2 裙子、3 bone 與 next 固定比例
    f32 fix = 0.5f;
    f32 y0 = 1, y1 = 0;       // 橢球：t 從上（0）到下（1）
};
struct Layer {
    f32 c0[P_COUNT], c1[P_COUNT];
    u8 sides = 3;
    f32 thick = 0.006f, flare = 0;
    Rgb8 color, trim;
    f32 trimW = 0;
    u8 kind = K_CLOTH, rough = 200, metal = 0;
    int faceCut = 0;          // 1 頭髮（露出臉）、2 兜帽（露出臉的橢圓）、3 面罩（只蓋下半臉）、4 只露眼睛
    std::vector<Prim> extra;
    Layer() { for (int i = 0; i < P_COUNT; i++) { c0[i] = 0; c1[i] = 0; } }
    Layer& cover(int part, f32 a = 0, f32 b = 1) { c0[part] = a; c1[part] = b; return *this; }
};

f32 primDist(const Prim& q, Vec3 p, f32& t) {
    if (q.type == 0) {
        Vec3 ab = q.b - q.a;
        f32 tt = dot(p - q.a, ab) / dot(ab, ab);
        t = tt;
        f32 tc = msat(tt);
        return len(p - (q.a + ab * tc)) - mlerp(q.ra, q.rb, tc);
    }
    t = (q.y0 - p.y) / (q.y0 - q.y1);
    return sd::ell(p, q.a, q.r);
}

struct Build {
    Skeleton sk;
    BodyShape sh;
    f32 H = 1.75f, u = 1, hs = 1;
    std::vector<Prim> prims;
    std::vector<Layer> layers;
    Rgb8 skin{216, 180, 150};
    Vec3 headC;
    f32 eyeY = 0, hairline = 0;
    Mesher add;               // 另外加上去的零件：臉、盔飾、披風、武器
    f32 shell = 0.011f;       // 裙子的殼有多厚（一半）；網格越粗要越厚才不會破洞
    bool faceHidden = false, mouthHidden = false;

    f32 faceMask(int mode, Vec3 p) const {
        f32 front = 1 - msmooth(-0.018f * H * hs, 0.0f, p.z - headC.z + 0.006f * H);   // 1＝在臉的那一側
        switch (mode) {
            case 1: { f32 below = 1 - msmooth(hairline - 0.012f * H, hairline + 0.004f * H, p.y); return 1 - front * below; }
            case 2: {
                f32 ex = p.x / (0.040f * H * hs), ey = (p.y - (eyeY - 0.012f * H * hs)) / (0.058f * H * hs);
                return 1 - front * (1 - msmooth(0.85f, 1.1f, ex * ex + ey * ey));
            }
            case 3: return front * (1 - msmooth(eyeY - 0.016f * H * hs, eyeY - 0.008f * H * hs, p.y));
            case 4: { f32 slit = (1 - msmooth(0.012f * H * hs, 0.017f * H * hs, mabs(p.y - eyeY))) * (1 - msmooth(0.036f * H * hs, 0.044f * H * hs, mabs(p.x))); return 1 - front * slit; }
        }
        return 1;
    }
    f32 mask(const Layer& L, const Prim& q, f32 t, Vec3 p) const {
        f32 a = L.c0[q.part], b = L.c1[q.part];
        if (b <= a) return 0;
        if (q.side < 2 && !(L.sides & (1 << q.side))) return 0;
        const f32 e = 0.03f;
        f32 m = (a <= 0 ? 1.0f : msmooth(a - e, a, t)) * (b >= 1 ? 1.0f : 1 - msmooth(b, b + e, t));
        if (L.faceCut && q.part == P_HEAD) m *= faceMask(L.faceCut, p);
        return m;
    }
    // 回傳距離；owner：最外面是哪一層（-1 是皮膚）
    f32 eval(Vec3 p, int* owner = nullptr, f32* dOut = nullptr, f32* tOut = nullptr) const {
        f32 d[48], t[48];
        f32* D = dOut ? dOut : d;
        f32* T = tOut ? tOut : t;
        f32 body = 1e9f;
        int n = (int)prims.size();
        for (int i = 0; i < n; i++) { D[i] = primDist(prims[i], p, T[i]); body = sd::uni(body, D[i], prims[i].k); }
        f32 best = body;
        int own = -1;
        f32 acc[48];
        for (int i = 0; i < n; i++) acc[i] = 0;
        for (int li = 0; li < (int)layers.size(); li++) {
            const Layer& L = layers[li];
            f32 dl = 1e9f;
            for (int i = 0; i < n; i++) {
                const Prim& q = prims[i];
                f32 m = mask(L, q, T[i], p);
                if (m <= 0) continue;
                f32 a = L.c0[q.part], b = L.c1[q.part];
                bool limb = q.part == P_UARM || q.part == P_FARM || q.part == P_THIGH || q.part == P_SHIN;
                acc[i] += (L.thick + (limb ? L.flare * msat((T[i] - a) / (b - a)) : 0.0f)) * m;
                dl = sd::uni(dl, D[i] - acc[i], q.k);
            }
            for (auto& e : L.extra) {
                f32 te, de = primDist(e, p, te);
                if (e.skin == 2) de = mmax(mabs(de + shell) - shell, L.extra.back().b.y - p.y);   // 空心的殼，下襬開口
                dl = sd::uni(dl, de, e.k);
            }
            if (dl <= best + 0.0006f) { own = li; best = mmin(best, dl); }
        }
        if (owner) *owner = own;
        return mmax(best, -p.y);
    }
    void weights(Vec3 p, int owner, const f32* D, const f32* T, u8* J, u8* W) const {
        f32 acc[B_COUNT];
        for (auto& x : acc) x = 0;
        f32 dmin = 1e9f;
        int n = (int)prims.size();
        for (int i = 0; i < n; i++) dmin = mmin(dmin, D[i]);
        const std::vector<Prim>* ex = owner >= 0 ? &layers[owner].extra : nullptr;
        f32 de[16], te[16];
        int ne = ex ? mmin((int)ex->size(), 16) : 0;
        for (int i = 0; i < ne; i++) { de[i] = primDist((*ex)[i], p, te[i]); if ((*ex)[i].skin == 2) de[i] = mabs(de[i] + shell) - shell; dmin = mmin(dmin, de[i]); }
        const f32 sig = 0.022f * H;
        auto one = [&](const Prim& q, f32 d, f32 t) {
            f32 w = 1 - (d - dmin) / sig;
            if (w <= 0) return;
            w *= w;
            if (q.skin == 1) {
                const Vec3* R = sk.rest;
                f32 w1 = 0.035f * H, w2 = 0.018f * H;
                f32 s = msmooth(R[B_SPINE].y - w1, R[B_SPINE].y + w1, p.y), c = msmooth(R[B_CHEST].y - w1, R[B_CHEST].y + w1, p.y);
                f32 nk = msmooth(R[B_NECK].y - w2, R[B_NECK].y + w2, p.y), hd = msmooth(R[B_HEAD].y - w2, R[B_HEAD].y + w2, p.y);
                acc[B_HIPS] += w * (1 - s); acc[B_SPINE] += w * (s - c); acc[B_CHEST] += w * (c - nk); acc[B_NECK] += w * (nk - hd); acc[B_HEAD] += w * hd;
            } else if (q.skin == 2) {
                f32 hipY = sk.rest[B_THIGH_L].y, right = msmooth(-0.05f * H, 0.05f * H, p.x);
                (void)t;
                f32 hemT = msat((hipY + 0.06f * H - p.y) / (0.22f * H));
                f32 kneeY = sk.rest[B_SHIN_L].y, low = msat((kneeY - p.y) / (0.2f * H));
                f32 leg = msmooth(0.1f, 0.6f, hemT) * 0.9f, shinW = leg * low * 0.8f, thighW = leg - shinW;
                acc[B_HIPS] += w * (1 - leg);
                acc[B_THIGH_L] += w * thighW * (1 - right); acc[B_THIGH_R] += w * thighW * right;
                acc[B_SHIN_L] += w * shinW * (1 - right); acc[B_SHIN_R] += w * shinW * right;
            } else if (q.skin == 3) {
                acc[q.bone] += w * (1 - q.fix);
                if (q.next != 255) acc[q.next] += w * q.fix; else acc[q.bone] += w * q.fix;
            } else {
                const f32 b = 0.2f;
                f32 wp = q.prev != 255 ? 1 - msmooth(-b, b, t) : 0, wn = q.next != 255 ? msmooth(1 - b, 1 + b, t) : 0;
                if (q.prev != 255) acc[q.prev] += w * wp;
                if (q.next != 255) acc[q.next] += w * wn;
                acc[q.bone] += w * mmax(1 - wp - wn, 0.0f);
            }
        };
        for (int i = 0; i < n; i++) one(prims[i], D[i], T[i]);
        for (int i = 0; i < ne; i++) one((*ex)[i], de[i], te[i]);
        int idx[4] = {0, 0, 0, 0};
        f32 val[4] = {0, 0, 0, 0};
        for (int b = 0; b < B_COUNT; b++) {
            f32 v = acc[b];
            for (int s = 0; s < 4; s++) if (v > val[s]) { for (int q = 3; q > s; q--) { val[q] = val[q - 1]; idx[q] = idx[q - 1]; } val[s] = v; idx[s] = b; break; }
        }
        f32 sum = val[0] + val[1] + val[2] + val[3];
        if (sum <= 0) { J[0] = B_HIPS; J[1] = J[2] = J[3] = 0; W[0] = 255; W[1] = W[2] = W[3] = 0; return; }
        int tot = 0;
        for (int s = 0; s < 4; s++) { J[s] = (u8)idx[s]; int q = (int)(val[s] / sum * 255 + 0.5f); if (q < 6) q = 0; W[s] = (u8)q; tot += q; }
        W[0] = (u8)mclamp((int)W[0] + 255 - tot, 0, 255);
        for (int s = 1; s < 4; s++) if (!W[s]) J[s] = 0;
    }
};

void bodyPrims(Build& B) {
    const Skeleton& sk = B.sk;
    const BodyShape& s = B.sh;
    const Vec3* J = sk.rest;
    f32 H = B.H, hs = B.hs;
    f32 m = mlerp(0.86f, 1.22f, s.build) * mlerp(1.0f, 0.90f, s.female);     // 四肢粗細
    f32 shW = J[B_UARM_R].x, hipW = J[B_THIGH_R].x;
    auto ell = [&](u8 part, Vec3 c, Vec3 r, f32 k, f32 y0, f32 y1) { Prim q; q.type = 1; q.part = part; q.a = c; q.r = r; q.k = k * H; q.skin = 1; q.y0 = y0; q.y1 = y1; B.prims.push_back(q); };
    auto cone = [&](u8 part, u8 side, Vec3 a, Vec3 b, f32 ra, f32 rb, u8 bone, int prev, int next, f32 k) {
        Prim q; q.part = part; q.side = side; q.a = a; q.b = b; q.ra = ra; q.rb = rb; q.bone = bone; q.prev = (u8)prev; q.next = (u8)next; q.k = k * H; B.prims.push_back(q);
    };
    f32 pelY = J[B_HIPS].y - 0.018f * H, waistY = mlerp(J[B_SPINE].y, J[B_CHEST].y, 0.45f), chestY = J[B_CHEST].y + 0.065f * H;
    f32 torsoTop = J[B_NECK].y, torsoBot = J[B_THIGH_L].y - 0.035f * H;
    f32 waistTop = mlerp(waistY, chestY, 0.5f), waistBot = mlerp(pelY, waistY, 0.55f);
    ell(P_PELVIS, {0, pelY, 0.004f * H}, {hipW + 0.047f * H * mlerp(0.92f, 1.12f, s.build), 0.078f * H, 0.066f * H * mlerp(0.92f, 1.15f, s.build)}, 0.03f, waistBot, torsoBot);
    ell(P_WAIST, {0, waistY, 0.002f * H - s.belly * 0.03f * H}, {0.074f * H * mlerp(0.9f, 1.2f, s.build) * mlerp(1.0f, 0.86f, s.female) + s.belly * 0.03f * H, 0.085f * H, 0.055f * H * mlerp(0.9f, 1.25f, s.build) + s.belly * 0.05f * H}, 0.035f, waistTop, waistBot);
    ell(P_CHEST, {0, chestY, 0.002f * H}, {shW * 0.84f, 0.105f * H, 0.066f * H * mlerp(0.9f, 1.22f, s.build)}, 0.035f, torsoTop, waistTop);
    if (s.female > 0.2f) for (int sx = -1; sx <= 1; sx += 2) ell(P_CHEST, {sx * 0.044f * H, chestY + 0.012f * H, -0.052f * H}, Vec3(0.040f, 0.038f, 0.034f) * (H * mlerp(0.6f, 1.0f, s.female)), 0.02f, torsoTop, waistTop);
    else for (int sx = -1; sx <= 1; sx += 2) ell(P_CHEST, {sx * 0.05f * H, chestY + 0.02f * H, -0.045f * H}, Vec3(0.052f, 0.04f, 0.026f) * (H * mlerp(0.85f, 1.15f, s.build)), 0.025f, torsoTop, waistTop);
    cone(P_NECK, 2, J[B_NECK] - Vec3(0, 0.02f * H, 0), J[B_HEAD] + Vec3(0, 0.025f * H, 0), 0.034f * H * mlerp(1.0f, 0.84f, s.female) * mlerp(0.92f, 1.15f, s.build), 0.03f * H * mlerp(1.0f, 0.86f, s.female), B_NECK, B_CHEST, B_HEAD, 0.02f);
    B.headC = J[B_HEAD] + Vec3(0, 0.062f * H * hs, -0.006f * H);
    { Prim q; q.type = 1; q.part = P_HEAD; q.a = B.headC; q.r = Vec3(0.046f, 0.066f, 0.056f) * (H * hs); q.k = 0.012f * H; q.skin = 3; q.bone = B_HEAD; q.y0 = B.headC.y + 0.066f * H * hs; q.y1 = J[B_HEAD].y - 0.012f * H; B.prims.push_back(q);
      q.a = J[B_HEAD] + Vec3(0, 0.026f * H * hs, -0.020f * H * hs); q.r = Vec3(0.036f, 0.040f, 0.042f) * (H * hs * mlerp(1.0f, 0.93f, s.female)); B.prims.push_back(q); }
    B.eyeY = J[B_HEAD].y + 0.060f * H * hs;
    B.hairline = B.eyeY + 0.043f * H * hs;
    for (int side = 0; side < 2; side++) {
        f32 sx = side ? 1.0f : -1.0f;
        int cl = side ? B_CLAV_R : B_CLAV_L, ua = side ? B_UARM_R : B_UARM_L, fa = side ? B_FARM_R : B_FARM_L, ha = side ? B_HAND_R : B_HAND_L;
        int th = side ? B_THIGH_R : B_THIGH_L, sn = side ? B_SHIN_R : B_SHIN_L, ft = side ? B_FOOT_R : B_FOOT_L, to = side ? B_TOE_R : B_TOE_L;
        Vec3 d = sk.armDir[side];
        cone(P_SHOULDER, side, J[cl] + Vec3(sx * 0.03f * H, -0.004f * H, 0), J[ua], 0.046f * H * m, 0.043f * H * m, cl, B_CHEST, ua, 0.03f);
        cone(P_UARM, side, J[ua], J[fa], 0.033f * H * m, 0.026f * H * m, ua, cl, fa, 0.016f);
        cone(P_FARM, side, J[fa], J[ha], 0.027f * H * m, 0.019f * H * mlerp(m, 1.0f, 0.5f), fa, ua, ha, 0.014f);
        cone(P_HAND, side, J[ha] + d * (0.012f * H), J[ha] + d * (0.068f * H), 0.019f * H, 0.024f * H, ha, fa, 255, 0.012f);
        cone(P_THIGH, side, J[th] + Vec3(0, 0.005f * H, 0.004f * H), J[sn], 0.058f * H * mlerp(0.9f, 1.18f, s.build) * mlerp(1.0f, 1.04f, s.female), 0.037f * H * m, th, B_HIPS, sn, 0.018f);
        cone(P_SHIN, side, J[sn], J[ft], 0.036f * H * m, 0.023f * H, sn, th, ft, 0.016f);
        cone(P_SHIN, side, mlerp(1.0f, 0.0f, 0.22f) * J[sn] + 0.22f * J[ft] + Vec3(0, 0, 0.012f * H), J[sn] * 0.55f + J[ft] * 0.45f + Vec3(0, 0, 0.008f * H), 0.033f * H * m, 0.024f * H * m, sn, 255, 255, 0.02f);
        f32 hr = 0.027f * H, tr = 0.021f * H;
        cone(P_FOOT, side, Vec3(J[ft].x, hr, 0.02f * H), Vec3(J[ft].x, tr, -0.075f * H), hr, tr, ft, sn, to, 0.016f);
        cone(P_FOOT, side, Vec3(J[ft].x, tr, -0.075f * H), Vec3(J[ft].x, tr * 0.92f, -0.118f * H), tr, tr * 0.9f, to, ft, 255, 0.012f);
    }
}

u8 matKind(const Json& j, u8 d) { if (!j.has("material")) return d; int k = kindByName(j["material"].str().c_str()); return k < 0 ? d : (u8)k; }
void matDefaults(u8 kind, u8& rough, u8& metal) {
    switch (kind) {
        case K_STEEL: rough = 80; metal = 255; break;
        case K_GOLD: rough = 85; metal = 255; break;
        case K_CHAIN: rough = 120; metal = 230; break;
        case K_LEATHER: rough = 170; metal = 0; break;
        case K_SILK: rough = 130; metal = 0; break;
        case K_HAIR: rough = 140; metal = 0; break;
        case K_GLOSS: rough = 60; metal = 0; break;
        case K_RUST: rough = 150; metal = 230; break;
        default: rough = 205; metal = 0;
    }
}

bool addPiece(Build& B, const Json& j, std::string* err) {
    std::string t = j.str("type", "");
    f32 H = B.H, u = B.u, hs = B.hs;
    const Vec3* J = B.sk.rest;
    Layer L;
    auto setMat = [&](u8 kind, u32 color, f32 thick) {
        L.kind = matKind(j, kind);
        matDefaults(L.kind, L.rough, L.metal);
        if (j.has("rough")) L.rough = (u8)(msat(j["rough"].f()) * 255);
        if (j.has("metal")) L.metal = (u8)(msat(j["metal"].f()) * 255);
        L.color = j.color("color", hexrgb(color));
        L.trim = j.color("trim", L.color);
        L.trimW = j.has("trim") ? j.f("trimWidth", 0.09f) : 0;
        L.thick = j.f("thick", thick) * u;
        std::string side = j.str("side", "both");
        L.sides = side == "L" ? 1 : side == "R" ? 2 : 3;
    };
    auto skirt = [&](f32 length, f32 width) {
        f32 top = mlerp(J[B_SPINE].y, J[B_CHEST].y, 0.1f), hipY = J[B_THIGH_L].y - 0.01f * H;
        f32 bot = mmax(J[B_THIGH_L].y - length * (J[B_THIGH_L].y - 0.02f * H), 0.03f * H);
        f32 waistR = 0.07f * H * mlerp(0.95f, 1.2f, B.sh.build), hipR = J[B_THIGH_R].x + 0.066f * H * mlerp(0.95f, 1.15f, B.sh.build);
        Prim q;
        q.skin = 2; q.k = 0.012f * H; q.part = P_EXTRA;
        q.a = {0, top, 0.004f * H}; q.b = {0, mmax(hipY, bot), 0.004f * H}; q.ra = waistR; q.rb = hipR;
        Prim low = q;
        q.b.y = bot;                              // 上段也記住下襬在哪（開口與蒙皮用）
        if (bot < hipY - 0.02f * H) {
            Prim up = q; up.b.y = hipY; up.skin = 3; up.bone = B_HIPS; up.next = 255; up.fix = 0;
            (void)up;
            low.a.y = hipY; low.b.y = bot; low.ra = hipR; low.rb = hipR + (hipY - bot) * 0.10f * width + 0.012f * H;
            q.b.y = hipY;
            L.extra.push_back(q);
            L.extra.push_back(low);
        } else L.extra.push_back(q);
        L.cover(P_PELVIS).cover(P_THIGH, 0, mmin(length * 0.9f, 0.6f));
    };
    std::string sleeve = j.str("sleeve", "long");
    auto sleeves = [&](f32 flare) {
        if (sleeve == "none") return;
        L.cover(P_SHOULDER);
        if (sleeve == "short") L.cover(P_UARM, 0, 0.5f);
        else { L.cover(P_UARM); L.cover(P_FARM, 0, j.f("sleeveLength", 0.9f)); }
        (void)flare;
    };
    if (t == "shirt" || t == "top") { setMat(K_CLOTH, 0xd8d2c4, 0.006f); L.cover(P_CHEST).cover(P_WAIST, 0, j.f("length", 1.0f)); sleeves(0); }
    else if (t == "tunic") { setMat(K_CLOTH, 0x7b8463, 0.008f); L.cover(P_CHEST).cover(P_WAIST).cover(P_PELVIS, 0, 0.75f); sleeves(0); skirt(j.f("length", 0.3f), 0.6f); }
    else if (t == "vest") { setMat(K_LEATHER, 0x5b4030, 0.009f); L.cover(P_CHEST).cover(P_WAIST, 0, j.f("length", 0.8f)); }
    else if (t == "bodysuit") { setMat(K_CLOTH, 0x1c1f26, 0.005f); L.cover(P_NECK, 0.3f, 1).cover(P_CHEST).cover(P_WAIST).cover(P_PELVIS).cover(P_SHOULDER).cover(P_UARM).cover(P_FARM).cover(P_THIGH).cover(P_SHIN); }
    else if (t == "pants") {
        setMat(K_CLOTH, 0x4a4f5a, 0.007f);
        std::string len = j.str("length", "long");
        L.cover(P_PELVIS).cover(P_WAIST, 0.8f, 1);
        if (len == "short") L.cover(P_THIGH, 0, 0.42f); else if (len == "knee") L.cover(P_THIGH); else { L.cover(P_THIGH); L.cover(P_SHIN, 0, 0.9f); }
        L.flare = j.f("flare", 0) * u;
    }
    else if (t == "shorts") { setMat(K_CLOTH, 0x3a3f4a, 0.006f); L.cover(P_PELVIS).cover(P_WAIST, 0.85f, 1).cover(P_THIGH, 0, j.f("length", 0.3f)); }
    else if (t == "robe") {
        setMat(K_CLOTH, 0xe8e4da, 0.009f);
        L.cover(P_CHEST).cover(P_WAIST).cover(P_PELVIS, 0, 0.5f);
        sleeves(0);
        if (sleeve == "long") L.flare = j.f("sleeveFlare", 0.012f) * u;
        skirt(j.f("length", 0.85f), j.f("width", 1.0f));
    }
    else if (t == "skirt") { setMat(K_CLOTH, 0x7a2f3a, 0.007f); L.cover(P_WAIST, 0.75f, 1); skirt(j.f("length", 0.45f), j.f("width", 1.0f)); }
    else if (t == "boots") { setMat(K_LEATHER, 0x3a2a1e, 0.008f); L.cover(P_FOOT).cover(P_SHIN, 1 - j.f("height", 0.5f), 1); }
    else if (t == "shoes") { setMat(K_LEATHER, 0x2a2a2e, 0.006f); L.cover(P_FOOT); }
    else if (t == "gloves") { setMat(K_LEATHER, 0x3a2a1e, 0.005f); L.cover(P_HAND).cover(P_FARM, 1 - j.f("length", 0.2f), 1); }
    else if (t == "cuirass") { setMat(K_STEEL, 0xb9c2cc, 0.014f); L.cover(P_CHEST).cover(P_WAIST, 0, j.f("length", 0.7f)); }
    else if (t == "chainmail") {
        setMat(K_CHAIN, 0x9aa3ad, 0.009f);
        L.cover(P_CHEST, j.f("neckline", 0.0f), 1).cover(P_WAIST).cover(P_PELVIS, 0, 0.7f);
        if (sleeve != "none") sleeves(0);
        if (j.has("skirt")) skirt(j.f("skirt", 0.25f), 0.7f);
    }
    else if (t == "pauldrons") {
        setMat(K_STEEL, 0xb9c2cc, 0.0f);
        f32 size = j.f("size", 1.0f);
        for (int side = 0; side < 2; side++) {
            if (!(L.sides & (1 << side))) continue;
            f32 sx = side ? 1.0f : -1.0f;
            Prim q; q.type = 1; q.skin = 3; q.fix = 0.45f; q.bone = side ? B_CLAV_R : B_CLAV_L; q.next = side ? B_UARM_R : B_UARM_L;
            q.a = J[side ? B_UARM_R : B_UARM_L] + Vec3(sx * 0.012f * H, 0.018f * H, 0);
            q.r = Vec3(0.062f, 0.046f, 0.066f) * (H * size); q.k = 0.006f * H;
            L.extra.push_back(q);
        }
    }
    else if (t == "bracers") { setMat(K_LEATHER, 0x4a3526, 0.008f); L.cover(P_FARM, 0.22f, 0.94f); }
    else if (t == "greaves") { setMat(K_STEEL, 0xb9c2cc, 0.010f); L.cover(P_SHIN, 0.06f, 0.9f); }
    else if (t == "tassets") { setMat(K_STEEL, 0xb9c2cc, 0.012f); L.cover(P_PELVIS, 0.35f, 1).cover(P_THIGH, 0, j.f("length", 0.5f)); L.flare = 0.01f * u; }
    else if (t == "belt") { setMat(K_LEATHER, 0x3a2a1e, 0.011f); L.cover(P_WAIST, 0.82f, 1).cover(P_PELVIS, 0, 0.1f); }
    else if (t == "sash") { setMat(K_SILK, 0x8c2f25, 0.010f); L.cover(P_WAIST, 0.5f, 1).cover(P_PELVIS, 0, 0.12f); }
    else if (t == "helmet") {
        setMat(K_STEEL, 0xb9c2cc, 0.013f);
        L.cover(P_HEAD, 0, j.f("depth", 0.46f));
        L.faceCut = j.boolean("open", true) ? 1 : 0;
        Rgb8 cc = j.color("crest", hexrgb(0xb3261e));
        if (j.has("crest")) {
            Mesher& m = B.add;
            m.col(cc).mat(K_HAIR, 0.6f).bone(B_HEAD);
            Vec3 top = B.headC + Vec3(0, 0.07f * H * hs, 0);
            m.tube({top + Vec3(0, 0, -0.03f * H), top + Vec3(0, 0.06f * H, 0), top + Vec3(0, 0.05f * H, 0.07f * H), top + Vec3(0, -0.05f * H, 0.12f * H)}, [&](f32 tt) { return (0.012f + 0.016f * msin(tt * PI)) * H; }, {8, 5});
        }
        if (j.boolean("horns", false)) {
            Mesher& m = B.add;
            m.col(hexrgb(0xe8e0cc)).mat(K_GLOSS, 0.4f).bone(B_HEAD);
            for (int sx = -1; sx <= 1; sx += 2) { Vec3 a = B.headC + Vec3(sx * 0.04f * H, 0.04f * H, 0); m.tube({a, a + Vec3(sx * 0.05f * H, 0.03f * H, 0), a + Vec3(sx * 0.07f * H, 0.09f * H, -0.01f * H)}, [&](f32 tt) { return 0.013f * H * (1 - tt * 0.9f); }, {7, 4}); }
        }
    }
    else if (t == "hood") { setMat(K_CLOTH, 0x2a2d34, 0.012f); L.cover(P_HEAD).cover(P_NECK).cover(P_CHEST, 0, 0.1f); L.faceCut = j.boolean("mask", false) ? 4 : 2; if (L.faceCut == 4) B.mouthHidden = true; }
    else if (t == "mask") { setMat(K_CLOTH, 0x2a2d34, 0.005f); L.cover(P_HEAD); L.faceCut = 3; B.mouthHidden = true; }
    else if (t == "headband") { setMat(K_CLOTH, 0xb3261e, 0.006f); L.cover(P_HEAD, 0.24f, 0.36f); }
    else if (t == "scarf") { setMat(K_CLOTH, 0xb3261e, 0.018f); L.cover(P_NECK).cover(P_CHEST, 0, 0.1f); }
    else if (t == "collar") { setMat(K_CLOTH, 0xe8e4da, 0.008f); L.cover(P_NECK, 0.35f, 1); }
    else if (t == "wraps") { setMat(K_CLOTH, 0xd8d2c4, 0.005f); std::string on = j.str("on", "arms"); if (on == "legs") L.cover(P_SHIN, 0.1f, 0.95f); else L.cover(P_FARM, 0.15f, 1).cover(P_HAND, 0, 0.6f); }
    else if (t == "layer") {
        setMat(K_CLOTH, 0x888888, 0.008f);
        const Json& c = j["cover"];
        for (size_t i = 0; i < c.k.size(); i++) for (int pp = 0; pp < P_EXTRA; pp++) if (c.k[i] == PART_NAME[pp]) L.cover(pp, c.a[i][0].f(0), c.a[i][1].f(1));
        L.flare = j.f("flare", 0) * u;
        L.faceCut = j.i("faceCut", 0);
    }
    else if (t == "cape") {
        Mesher& m = B.add;
        Rgb8 col = j.color("color", hexrgb(0x8c2f25)), lining = j.color("lining", col);
        f32 len = j.f("length", 0.55f) * H, shW = J[B_UARM_R].x * 0.92f, top = J[B_UARM_R].y + 0.02f * H, back = 0.072f * H * mlerp(0.9f, 1.2f, B.sh.build);
        m.mat(K_CLOTH, 0.85f);
        auto fn = [&](f32 uu, f32 vv) { f32 ph = (uu * 2 - 1) * 1.25f, R = shW * (1.02f + vv * 0.22f); return Vec3(msin(ph) * R, top - vv * len - (1 - mcos(ph)) * 0.02f * H, back * 0.55f + mcos(ph) * R * 0.48f + vv * 0.07f * H + 0.011f * H * msin(uu * 17) * vv); };
        for (int face = 0; face < 2; face++) {
            size_t v0 = m.out.v.size();
            m.col(face ? lining : col);
            MeshSurfOpt so; so.flip = face == 0;
            m.surf(fn, 14, 10, so);
            for (size_t k = v0; k < m.out.v.size(); k++) {
                Vtx& x = m.out.v[k];
                f32 vv = msat((top - x.p.y) / len), wb = msmooth(0.04f, 0.55f, vv);
                x.j[0] = B_CHEST; x.j[1] = B_BACK; x.w[1] = (u8)(wb * 255); x.w[0] = 255 - x.w[1];
                if (face) x.p = x.p - x.n * 0.004f;
                x.ao = (u8)(255 * (face ? 0.55f : 1.0f));
            }
        }
        return true;
    }
    else if (t == "quiver") {
        Mesher& m = B.add;
        m.bone(B_CHEST).col(j.color("color", hexrgb(0x5b4030))).mat(K_LEATHER, 0.7f);
        m.push().move(0.07f * H, J[B_CHEST].y + 0.02f * H, 0.085f * H).rz(-0.35f).rx(0.12f).cyl(0.04f * H, 0.34f * H, 10, 0.006f);
        m.col(hexrgb(0xe8e2d0)).mat(K_SILK, 0.8f);
        for (int i = 0; i < 5; i++) m.push().move(mcos(i * 1.3f) * 0.016f * H, 0.33f * H, msin(i * 1.3f) * 0.016f * H).box(0.004f * H, 0.08f * H, 0.02f * H, 0).pop();
        m.pop();
        return true;
    }
    else {
        if (err) *err = "沒有「" + t + "」這種服裝。可用的：" + std::string(outfitTypes());
        return false;
    }
    B.layers.push_back(L);
    return true;
}

void addHair(Build& B, const Json& j) {
    std::string style = j.str("style", "short");
    if (style == "bald" || style == "none") return;
    f32 H = B.H, hs = B.hs;
    Layer L;
    L.kind = K_HAIR; L.rough = 140; L.metal = 0;
    L.color = j.color("color", hexrgb(0x1d1612));
    L.trim = L.color;
    L.thick = 0.008f * H * hs;
    L.faceCut = 1;
    f32 lower = style == "long" || style == "ponytail" || style == "bob" || style == "braid" ? 0.78f : 0.58f;
    L.cover(P_HEAD, 0, lower);
    Vec3 c = B.headC;
    auto blob = [&](Vec3 p, Vec3 r) { Prim q; q.type = 1; q.skin = 3; q.fix = 0; q.bone = B_HEAD; q.a = p; q.r = r; q.k = 0.012f * H; L.extra.push_back(q); };
    auto strand = [&](Vec3 a, Vec3 b, f32 ra, f32 rb, bool toChest) { Prim q; q.a = a; q.b = b; q.ra = ra; q.rb = rb; q.bone = B_HEAD; q.next = toChest ? B_CHEST : 255; q.skin = toChest ? 0 : 3; q.fix = 0; q.k = 0.012f * H; L.extra.push_back(q); };
    if (style == "topknot") { blob(c + Vec3(0, 0.072f, 0.008f) * (H * hs), Vec3(0.02f, 0.024f, 0.02f) * (H * hs)); }
    else if (style == "bun") { blob(c + Vec3(0, 0.03f, 0.06f) * (H * hs), Vec3(0.028f, 0.028f, 0.026f) * (H * hs)); }
    else if (style == "ponytail") { strand(c + Vec3(0, 0.035f, 0.052f) * (H * hs), c + Vec3(0, -0.02f, 0.09f) * (H * hs), 0.02f * H * hs, 0.017f * H * hs, false); strand(c + Vec3(0, -0.02f, 0.09f) * (H * hs), c + Vec3(0, -0.2f * (H / hs), 0.075f * H) , 0.017f * H * hs, 0.008f * H, true); }
    else if (style == "long") { strand(c + Vec3(0, -0.02f, 0.035f) * (H * hs), Vec3(0, B.sk.rest[B_CHEST].y + 0.04f * H, 0.07f * H), 0.05f * H * hs, 0.045f * H, true); }
    else if (style == "braid") { strand(c + Vec3(0, -0.01f, 0.05f) * (H * hs), Vec3(0, B.sk.rest[B_CHEST].y - 0.02f * H, 0.075f * H), 0.022f * H, 0.012f * H, true); }
    else if (style == "spiky") { for (int i = 0; i < 7; i++) { f32 a = i * 0.9f; Vec3 d = norm(Vec3(mcos(a) * 0.7f, 0.8f, msin(a) * 0.7f + 0.2f)); strand(c + d * (0.05f * H * hs), c + d * (0.095f * H * hs), 0.016f * H, 0.004f * H, false); } }
    B.layers.insert(B.layers.begin(), L);      // 頭髮在最裡面：頭盔、兜帽、頭帶都蓋在它外面
}

void addFace(Build& B, const Json& j) {
    f32 H = B.H, hs = B.hs, s = H * hs;
    Mesher& m = B.add;
    m.bone(B_HEAD);
    auto surfZ = [&](f32 x, f32 y) {
        f32 z0 = B.headC.z - 0.12f * s, z1 = B.headC.z;
        for (int i = 0; i < 18; i++) { f32 zm = (z0 + z1) * 0.5f; if (B.eval({x, y, zm}) < 0) z1 = zm; else z0 = zm; }
        return z1;
    };
    Rgb8 eye = j.color("eye", hexrgb(0x2b1d14)), brow = j.color("brow", hexrgb(0x1d1612));
    for (int sx = -1; sx <= 1; sx += 2) {
        f32 x = sx * 0.0185f * s, z = surfZ(x, B.eyeY);
        m.col(hexrgb(0xf2efe9)).mat(K_GLOSS, 0.25f);
        m.push().move(x, B.eyeY, z + 0.0035f * s).ball(0.0092f * s, 0.0058f * s, 0.006f * s, 10, 6).pop();
        m.col(eye).mat(K_GLOSS, 0.15f);
        m.push().move(x, B.eyeY, z - 0.0005f * s).ball(0.0046f * s, 0.0048f * s, 0.003f * s, 8, 5).pop();
        f32 zb = surfZ(x, B.eyeY + 0.013f * s);
        m.col(brow).mat(K_HAIR, 0.7f);
        m.push().move(x, B.eyeY + 0.0135f * s, zb - 0.001f * s).rz(sx * -0.14f).box(0.02f * s, 0.0042f * s, 0.006f * s, 0.0015f * s).pop();
        // 耳朵
        m.col(B.skin).mat(K_SKIN, 0.6f);
        m.push().move(sx * 0.0465f * s, B.eyeY - 0.006f * s, B.headC.z + 0.006f * s).ball(0.006f * s, 0.014f * s, 0.009f * s, 6, 5).pop();
    }
    if (!B.mouthHidden) {
        f32 zn = surfZ(0, B.eyeY - 0.018f * s);
        m.col(B.skin).mat(K_SKIN, 0.6f);
        m.tube({{0, B.eyeY - 0.002f * s, zn + 0.004f * s}, {0, B.eyeY - 0.022f * s, zn - 0.0085f * s}}, [&](f32 t) { return (0.0045f + 0.004f * t) * s; }, {6, 2});
        f32 zm = surfZ(0, B.eyeY - 0.038f * s);
        m.col(j.color("lips", hexrgb(0x8a4a42))).mat(K_SKIN, 0.5f);
        m.push().move(0, B.eyeY - 0.038f * s, zm + 0.001f * s).ball(0.012f * s, 0.003f * s, 0.004f * s, 8, 4).pop();
    }
}

void meshBody(const Build& B, Mesh& out, f32 step) {
    Mesher m;
    MeshSdfOpt o;
    o.ao = 0.9f;
    f32 H = B.H;
    o.material = [&](Vec3 p, Vec3, Mesher& mm) {
        f32 D[48], T[48];
        int owner;
        B.eval(p, &owner, D, T);
        if (owner < 0) { mm.c = B.skin; mm.kind = K_SKIN; mm.rough = 150; mm.metal = 0; }
        else {
            const Layer& L = B.layers[owner];
            mm.c = L.color; mm.kind = L.kind; mm.rough = L.rough; mm.metal = L.metal;
            if (L.trimW > 0) {
                bool tr = false;
                for (int i = 0; i < (int)B.prims.size() && !tr; i++) {
                    const Prim& q = B.prims[i];
                    f32 a = L.c0[q.part], b = L.c1[q.part];
                    if (b <= a || b >= 1 || q.type != 0) continue;
                    if (D[i] < L.thick + L.flare + 0.004f && T[i] > b - L.trimW && T[i] < b + 0.06f) tr = true;
                }
                for (auto& e : L.extra) { f32 te; f32 de = primDist(e, p, te); f32 hem = L.extra.back().b.y; if (e.skin == 2 && mabs(de + B.shell) - B.shell < 0.004f && p.y < hem + L.trimW * 0.5f * (L.extra[0].a.y - hem)) tr = true; }
                if (tr) { mm.c = L.trim; if (L.kind == K_CLOTH || L.kind == K_SILK) { mm.kind = K_SILK; mm.rough = 120; } }
            }
        }
        B.weights(p, owner, D, T, mm.bj, mm.bw);
    };
    Aabb bb;
    for (auto& q : B.prims) { f32 r = q.type ? mmax(q.r.x, mmax(q.r.y, q.r.z)) : mmax(q.ra, q.rb); bb.add(q.a - Vec3(r)); bb.add(q.a + Vec3(r)); if (!q.type) { bb.add(q.b - Vec3(r)); bb.add(q.b + Vec3(r)); } }
    for (auto& L : B.layers) for (auto& q : L.extra) { f32 r = q.type ? mmax(q.r.x, mmax(q.r.y, q.r.z)) : mmax(q.ra, q.rb); bb.add(q.a - Vec3(r)); bb.add(q.a + Vec3(r)); if (!q.type) { bb.add(q.b - Vec3(r)); bb.add(q.b + Vec3(r)); } }
    f32 pad = 0.03f * H + step * 2;
    Vec3 lo = bb.lo - Vec3(pad), hi = bb.hi + Vec3(pad);
    lo.y = -step * 1.5f;
    m.sdf([&](Vec3 p) { return B.eval(p); }, lo, hi, step, o);
    out = std::move(m.out);
}
}  // namespace

const char* outfitTypes() { return "shirt,top,tunic,vest,bodysuit,pants,shorts,robe,skirt,boots,shoes,gloves,cuirass,chainmail,pauldrons,bracers,greaves,tassets,belt,sash,helmet,hood,mask,headband,scarf,collar,wraps,cape,quiver,layer"; }
const char* hairStyles() { return "short,topknot,bun,ponytail,long,braid,spiky,bob,bald"; }

BodyShape parseBody(const Json& j) {
    BodyShape s;
    s.height = mclamp(j.f("height", s.height), 0.8f, 3.0f);
    s.build = msat(j.f("build", s.build));
    s.shoulders = mclamp(j.f("shoulders", 1), 0.7f, 1.5f);
    s.hips = mclamp(j.f("hips", 1), 0.7f, 1.4f);
    s.legs = mclamp(j.f("legs", 1), 0.8f, 1.2f);
    s.arms = mclamp(j.f("arms", 1), 0.8f, 1.25f);
    s.head = mclamp(j.f("head", 1), 0.8f, 1.6f);
    s.female = msat(j.f("female", 0));
    s.belly = msat(j.f("belly", 0));
    return s;
}

bool buildCharacter(const Json& spec, Character& out, std::string* err) {
    Build B;
    B.sh = parseBody(spec["body"]);
    B.sk.build(B.sh);
    B.H = B.sh.height; B.u = B.H / 1.75f; B.hs = B.sh.head;
    B.skin = spec.color("skin", hexrgb(0xd8b496));
    bodyPrims(B);
    bool hasPelvis = false, hasChest = false;
    const Json& outfit = spec["outfit"];
    for (size_t i = 0; i < outfit.size(); i++) {
        if (!addPiece(B, outfit[i], err)) return false;
        if (outfit[i].str("type", "") != "cape" && outfit[i].str("type", "") != "quiver" && !B.layers.empty()) {
            const Layer& L = B.layers.back();
            if (L.c1[P_PELVIS] - L.c0[P_PELVIS] > 0.6f || !L.extra.empty()) hasPelvis = true;
            if (L.c1[P_CHEST] - L.c0[P_CHEST] > 0.6f) hasChest = true;
        }
    }
    // 沒有指定下身或上身的衣服時，自動補上基本的布料
    if (!hasPelvis) { Layer L; L.color = hexrgb(0x3a3f4a); L.thick = 0.004f * B.u; L.cover(P_PELVIS).cover(P_THIGH, 0, 0.22f); B.layers.insert(B.layers.begin(), L); }
    if (!hasChest) { Layer L; L.color = hexrgb(0x3a3f4a); L.thick = 0.004f * B.u; L.cover(P_CHEST, 0.2f, 1); B.layers.insert(B.layers.begin(), L); }
    if (spec.has("hair")) addHair(B, spec["hair"]);
    else { Json h = Json::obj(); addHair(B, h); }
    int detail = spec.i("detail", 1);
    if (B.prims.size() > 48) { if (err) *err = "身體零件太多"; return false; }
    if (detail >= 1) addFace(B, spec["face"]);
    f32 step = (detail >= 2 ? 0.0125f : detail == 1 ? 0.017f : 0.024f) * mmax(B.u, 0.8f);
    f32 lodStep = mmax(step * 1.8f, 0.032f * B.u);
    B.shell = mmax(0.011f * B.u, step * 0.9f);
    meshBody(B, out.mesh, step);
    B.shell = lodStep * 0.9f;
    meshBody(B, out.lod, lodStep);
    f32 farStep = mmax(lodStep * 1.75f, 0.058f * B.u);
    B.shell = farStep * 0.9f;
    meshBody(B, out.far, farStep);
    // 武器
    out.weapon.clear(); out.offWeapon.clear();
    out.weaponInfo = PropInfo();
    const Json& ws = spec["weapons"];
    Mesh weapons;
    for (size_t i = 0; i < ws.size(); i++) {
        Mesh wm;
        PropInfo info;
        if (!buildProp(ws[i], wm, &info, err)) return false;
        bool left = ws[i].str("hand", "R") == "L";
        int pb = left ? B_PROP_L : B_PROP_R;
        Mat4 x = mxf(B.sk.restXf(pb));
        int bone = pb;
        std::string type = ws[i].str("type", "");
        if (type == "shield" || ws[i].str("mount", "") == "forearm") {
            x = x * mtranslate(Vec3(left ? -0.05f : 0.05f, 0, 0.13f) * B.u) * mry(left ? PI / 2 : -PI / 2);
            bone = left ? B_FARM_L : B_FARM_R;
        }
        weapons.append(wm, &x, bone);
        if (left) out.offWeapon = type; else { out.weapon = type; out.weaponInfo = info; }
    }
    out.mesh.append(B.add.out);
    out.mesh.append(weapons);
    out.lod.append(weapons);
    out.far.append(weapons);
    if (!B.add.out.v.empty()) {   // 遠距離版本只留披風這種大件
        Mesh big;
        const Mesh& a = B.add.out;
        std::vector<i32> map(a.v.size(), -1);
        for (size_t t = 0; t + 2 < a.idx.size(); t += 3) {
            bool keep = false;
            for (int k = 0; k < 3; k++) if (a.v[a.idx[t + k]].j[1] == B_BACK || a.v[a.idx[t + k]].j[0] == B_CHEST) keep = true;
            if (!keep) continue;
            for (int k = 0; k < 3; k++) { u32 vi = a.idx[t + k]; if (map[vi] < 0) { map[vi] = (i32)big.v.size(); big.v.push_back(a.v[vi]); } big.idx.push_back((u32)map[vi]); }
        }
        out.lod.append(big);
        out.far.append(big);
    }
    out.name = spec.str("name", "character");
    out.shape = B.sh;
    out.sk = B.sk;
    out.radius = 0.2f * B.H * mlerp(0.9f, 1.2f, B.sh.build);
    return true;
}

}  // namespace mo
