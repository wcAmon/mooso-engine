// 樹與灌木。先長出骨架（樹幹 → 主枝 → 細枝，每一層照規則從上一層分出來），再把每根枝條包成管子，
// 最後在最細的那一層撒葉片。葉片的法線朝樹冠外面、越裡面越暗，所以整團葉子的明暗像一顆有體積的球，而不是一堆碎片。
// 分枝規則參考 Weber–Penn 的參數化樹（Blender 的 Sapling Tree Gen 也是這一套），只留下最有用的幾個參數。
#include "../core/noise.h"
#include "props.h"

namespace mo {

namespace {
struct Branch { std::vector<Vec3> p; std::vector<f32> r; int level; };
struct TreeCfg {
    f32 height = 6, trunkR = 0.2f;
    f32 trunkLen = 0.66f;                    // 樹幹佔樹高的比例（其餘由樹枝往上長）
    f32 crownBase = 0.34f;                   // 樹枝從樹幹的哪裡開始長（0～1）
    int levels = 3;                          // 樹幹以外再分幾層
    int count[3] = {9, 4, 3};                // 每一層：一根枝條上再長幾根
    f32 angle[3] = {62, 48, 42};             // 和上一層的夾角（度）
    f32 ratio[3] = {0.62f, 0.52f, 0.5f};     // 長度是上一層的幾倍
    f32 up[3] = {0.5f, 0.25f, 0.1f};         // 往上彎的傾向（負的下垂）
    f32 wiggle = 0.3f;                       // 彎彎曲曲的程度
    f32 cone = 0;                            // 0＝圓的樹冠（中段的枝最長）；1＝圓錐（越下面越長）
    int leaves = 2400;
    f32 leafLen = 0.4f, leafWid = 0.25f;
    int leafMode = 0;                        // 0 闊葉、1 針葉（沿著枝條左右排）、2 垂枝
    int stems = 1;                           // 從地面長出幾根（灌木大於 1）
    f32 stemSpread = 0;
};

Vec3 pointAt(const Branch& b, f32 t, Vec3* tangent, f32* radius) {
    f32 x = msat(t) * (b.p.size() - 1);
    size_t i = (size_t)mmin(x, (f32)b.p.size() - 2);
    f32 f = x - i;
    if (tangent) *tangent = norm(b.p[i + 1] - b.p[i]);
    if (radius) *radius = mlerp(b.r[i], b.r[i + 1], f);
    return lerp(b.p[i], b.p[i + 1], f);
}

void grow(std::vector<Branch>& out, const TreeCfg& c, Rng& r, Vec3 start, Vec3 dir, f32 length, f32 radius, int level) {
    int n = level == 0 ? 9 : level == 1 ? 6 : level == 2 ? 4 : 3;
    Branch b;
    b.level = level;
    Vec3 p = start, d = dir;
    f32 step = length / n, up = level == 0 ? 0.5f : c.up[level > 3 ? 2 : level - 1];
    for (int i = 0; i <= n; i++) {
        f32 t = (f32)i / n;
        f32 taper = level == 0 ? (1 - 0.68f * t) * (1 + 0.55f * mexp(-t * 16)) : (1 - 0.78f * t);
        b.p.push_back(p);
        b.r.push_back(mmax(radius * taper, 0.006f));
        Vec3 jit(r.range(-1, 1), r.range(-1, 1), r.range(-1, 1));
        d = norm(d + jit * (c.wiggle * (level == 0 ? 0.3f : 1.0f) * 1.6f / n) + Vec3(0, up * 2.2f / n, 0));
        p = p + d * step;
    }
    size_t self = out.size();
    out.push_back(b);
    if (level >= c.levels || level > 2) return;
    int kids = c.count[level];
    f32 t0 = level == 0 ? c.crownBase : 0.22f;
    f32 az0 = r.f() * TAU;
    for (int k = 0; k < kids; k++) {
        f32 u = (k + r.range(0.25f, 0.75f)) / kids;                 // 沿著母枝均勻分布
        f32 t = t0 + (0.97f - t0) * u;
        Vec3 tan;
        f32 pr;
        Vec3 pos = pointAt(out[self], t, &tan, &pr);
        f32 az = az0 + k * 2.39996323f + r.range(-0.35f, 0.35f);    // 黃金角：枝條繞著母枝均勻散開
        Vec3 s0 = perp(tan), s1 = cross(tan, s0);
        Vec3 side = s0 * mcos(az) + s1 * msin(az);
        if (level > 0 && side.y < -0.2f) side = norm(side + Vec3(0, 0.6f, 0) - tan * dot(tan, Vec3(0, 0.6f, 0)));   // 細枝不往正下方長
        f32 ang = c.angle[level] * DEG * r.range(0.82f, 1.15f);
        Vec3 cd = norm(tan * mcos(ang) + side * msin(ang));
        f32 shape = level == 0 ? mlerp(0.5f + 0.5f * msin(PI * mclamp(0.12f + 0.8f * u, 0.0f, 1.0f)), 1.0f - 0.82f * u, c.cone) : 1 - 0.45f * u;
        f32 len = length * c.ratio[level] * shape * r.range(0.85f, 1.15f);
        grow(out, c, r, pos, cd, len, mmax(pr * (level == 0 ? 0.5f : 0.6f), 0.008f), level + 1);
    }
}

void buildTreeCfg(Mesher& m, const Json& j, PropInfo& in, TreeCfg c, Rgb8 leaf, Rgb8 leaf2, Rgb8 bark) {
    u32 seed = (u32)j.i("seed", 1);
    Rng r(seed, 3);
    int lod = j.i("lod", 0);
    f32 density = j.f("density", 1), lsize = j.f("leafSize", 1), spread = j.f("spread", 1);
    c.leaves = (int)(c.leaves * density);
    c.leafLen *= lsize; c.leafWid *= lsize;
    for (auto& x : c.ratio) x *= spread;
    if (lod == 1) {       // 遠的版本：少一層細枝，葉子少而大
        if (c.levels > 1) { c.levels--; c.leaves = c.leaves * 2 / 7; c.leafLen *= 1.9f; c.leafWid *= 1.9f; }
        else { c.leaves = c.leaves / 3; c.leafLen *= 1.5f; c.leafWid *= 1.6f; }
    } else if (lod >= 2) {   // 更遠：只剩樹幹、幾根主枝和幾十片大葉子，輪廓對就好
        if (c.levels > 1) { c.levels = 1; c.count[0] = mmin(c.count[0], 8); c.leaves = c.leaves / 22; c.leafLen *= 3.3f; c.leafWid *= 3.6f; c.ratio[0] *= 1.1f; }
        else { c.count[0] = mmax(c.count[0] / 2, 5); c.leaves = c.leaves / 8; c.leafLen *= 1.9f; c.leafWid *= 2.5f; }
    }
    std::vector<Branch> br;
    for (int s = 0; s < c.stems; s++) {
        Vec3 d(0, 1, 0), base(0, -0.15f, 0);
        if (c.stems > 1) {
            f32 a = s * TAU / c.stems + r.range(-0.3f, 0.3f), tilt = c.stemSpread * r.range(0.5f, 1.0f);
            d = norm(Vec3(mcos(a) * tilt, 1, msin(a) * tilt));
            base = Vec3(mcos(a), 0, msin(a)) * (c.trunkR * 1.5f) + Vec3(0, -0.05f, 0);
        } else d = norm(Vec3(r.range(-0.07f, 0.07f), 1, r.range(-0.07f, 0.07f)));
        grow(br, c, r, base, d, c.height * c.trunkLen * (c.stems > 1 ? r.range(0.75f, 1.0f) : 1.0f), c.trunkR, 0);
    }
    // 枝條 → 管子
    for (auto& b0 : br) {
        // 越細的枝條斷面邊數越少、節數也越少：面數留給看得到的地方
        f32 r0 = b0.r[0];
        int seg = r0 > 0.11f ? 10 : r0 > 0.05f ? 7 : r0 > 0.022f ? 5 : r0 > 0.011f ? 4 : 3;
        if (lod) { if (b0.level >= 2 || r0 < 0.018f) continue; seg = mmax(3, seg * 3 / 5); }
        Branch b = b0;
        if (seg <= 4 && b.p.size() > 3) { size_t n = b.p.size(), h = n / 2; b.p = {b0.p[0], b0.p[h], b0.p[n - 1]}; b.r = {b0.r[0], b0.r[h], b0.r[n - 1]}; }
        m.col(bark).mat(K_BARK, 0.9f);
        const Branch* bp = &b;
        m.tube(b.p, [bp](f32 t) { f32 x = t * (bp->r.size() - 1); size_t i = (size_t)mmin(x, (f32)bp->r.size() - 2); return mlerp(bp->r[i], bp->r[i + 1], x - i); },
               {seg, b.level == 0 && c.stems == 1 ? (lod ? 1 : 2) : 0, b.level == 0 ? 1 : 0});
    }
    // 樹皮：直的溝紋加明暗
    for (auto& x : m.out.v) {
        Vec3 q(x.p.x * 7, x.p.y * 1.3f, x.p.z * 7);
        f32 nz = fbm3(q, 3, seed + 11);
        x.p = x.p + x.n * (nz * mmin(0.02f, c.trunkR * 0.12f));
        f32 t = 1 + nz * 0.28f;
        x.c = {(u8)mclamp(x.c.r * t, 0.0f, 255.0f), (u8)mclamp(x.c.g * t, 0.0f, 255.0f), (u8)mclamp(x.c.b * t, 0.0f, 255.0f)};
    }
    // 樹冠的中心與大小（葉片的法線、明暗都照它算）
    Aabb crown;
    for (auto& b : br) if (b.level == c.levels) for (auto& p : b.p) crown.add(p);
    if (!crown.valid()) crown.add(Vec3(0, c.height * 0.7f, 0));
    Vec3 cc = (crown.lo + crown.hi) * 0.5f, ch = (crown.hi - crown.lo) * 0.5f + Vec3(0.3f);
    // 葉子長在最末一層的枝條上；闊葉樹的上一層也長一些（佔三成），樹冠才不會只有外面一圈
    f32 total = 0;
    auto share = [&](const Branch& b) { return b.level == c.levels ? 1.0f : (c.leafMode == 0 && c.levels >= 2 && b.level == c.levels - 1) ? 1.2f : 0.0f; };
    for (auto& b : br) total += share(b);
    if (c.leaves > 0 && total > 0) {
        for (auto& b : br) {
            f32 sh = share(b);
            if (sh <= 0) continue;
            f32 per = c.leaves * sh / total;
            f32 blen = 0;
            for (size_t i = 1; i < b.p.size(); i++) blen += len(b.p[i] - b.p[i - 1]);
            int n = (int)per + (r.f() < per - (int)per ? 1 : 0);
            if (c.leafMode == 1) n = mmax(2, (int)(blen / (c.leafLen * (lod >= 2 ? 0.5f : lod ? 0.42f : 0.2f))));
            for (int i = 0; i < n; i++) {
                Vec3 tan;
                f32 t = c.leafMode == 1 ? 0.12f + 0.88f * (i + 0.5f) / n : r.range(0.15f, 1.0f);
                Vec3 pos = pointAt(b, t, &tan, nullptr);
                Vec3 rel((pos.x - cc.x) / ch.x, (pos.y - cc.y) / ch.y, (pos.z - cc.z) / ch.z);
                Vec3 outward = norm(c.cone > 0.5f ? Vec3(pos.x, ch.x * 0.35f, pos.z) : Vec3(rel.x, rel.y + 0.15f, rel.z));
                f32 depth = msat(c.cone > 0.5f ? len(Vec3(pos.x, 0, pos.z)) / mmax((1 - (pos.y - crown.lo.y) / mmax(crown.hi.y - crown.lo.y, 0.1f)) * ch.x, 0.3f) : len(rel));
                f32 a = msmooth(0.25f, 0.95f, depth);
                Vec3 dir, side;
                f32 L = c.leafLen * r.range(0.75f, 1.25f), W = c.leafWid * r.range(0.8f, 1.2f), fold = 0.18f;
                if (c.leafMode == 1) {            // 針葉：貼著枝條一左一右，稍微下垂；每一對轉一個角度，從哪邊看都有面
                    Vec3 lat = norm(cross(tan, Vec3(0, 1, 0)));
                    f32 roll = ((i >> 1) % 3 - 1) * 0.75f + r.range(-0.25f, 0.25f);
                    Vec3 lat2 = norm(lat * mcos(roll) + cross(tan, lat) * msin(roll));
                    dir = norm(tan * 0.8f + lat2 * ((i & 1) ? 0.85f : -0.85f) + Vec3(0, -0.25f, 0));
                    side = norm(cross(dir, cross(tan, lat2)));
                    L *= 1.2f - 0.6f * t; fold = 0.32f;
                } else if (c.leafMode == 2) {     // 垂枝：葉子順著枝條往下掛
                    dir = norm(tan * 0.5f + Vec3(r.range(-0.3f, 0.3f), -1, r.range(-0.3f, 0.3f)));
                    side = norm(cross(dir, outward));
                    pos = pos + Vec3(r.range(-1, 1), r.range(-1, 0.2f), r.range(-1, 1)) * (L * 0.5f);
                } else {
                    dir = norm(tan * 0.35f + outward * 0.75f + Vec3(r.range(-1, 1), r.range(-0.6f, 0.8f), r.range(-1, 1)) * 0.7f);
                    side = norm(cross(dir, Vec3(r.range(-1, 1), r.range(-1, 1), r.range(-1, 1))));
                    pos = pos + Vec3(r.range(-1, 1), r.range(-1, 1), r.range(-1, 1)) * (L * (lod >= 2 ? 0.15f : 0.55f));
                }
                Vec3 lup = cross(side, dir);
                if (dot(lup, outward) < 0) { side = side * -1.0f; lup = lup * -1.0f; }
                Vec3 nn = norm(outward * 0.72f + lup * 0.28f);
                f32 ao = (0.42f + 0.58f * a) * (0.82f + 0.18f * msat(rel.y * 0.5f + 0.5f));
                m.col(mixrgb(leaf, leaf2, msat(r.f() * (0.2f + 0.8f * a)))).mat(K_LEAF, 0.82f, 0, 0.35f + 0.65f * a);
                m.leaf(pos, dir, side, L, W, &nn, ao, fold);
            }
        }
        m.out.twoSided = true;
    }
    f32 tr = c.trunkR * (c.stems > 1 ? 2.5f : 1.0f);
    in.box = {{-tr, 0, -tr}, {tr, c.height * 0.5f, tr}};
    in.albedo = c.leaves > 0 ? leaf : bark;
}
Rgb8 col(const Json& j, const char* k, u32 d) { return j.color(k, hexrgb(d)); }
}  // namespace

void buildTree(Mesher& m, const Json& j, PropInfo& in, const std::string& type) {
    TreeCfg c;
    std::string style = j.str("style", type == "pine" ? "pine" : type == "bush" ? "bush" : "oak");
    u32 leaf = 0x4d7a35, leaf2 = 0x86a044, bark = 0x4b3a2a;
    if (style == "pine") {
        c.height = 7.5f; c.trunkLen = 1.0f; c.crownBase = 0.16f; c.levels = 1; c.count[0] = 46; c.angle[0] = 80; c.ratio[0] = 0.36f; c.up[0] = -0.3f;
        c.wiggle = 0.1f; c.cone = 1; c.leafMode = 1; c.leafLen = 0.6f; c.leafWid = 0.36f; c.trunkR = 0.17f;
        leaf = 0x2f4a2c; leaf2 = 0x4a6b3a; bark = 0x4a3728;
    } else if (style == "birch") {
        c.height = 7.5f; c.trunkR = 0.13f; c.trunkLen = 0.85f; c.crownBase = 0.42f; c.count[0] = 10; c.angle[0] = 42; c.ratio[0] = 0.3f; c.up[0] = 0.5f;
        c.leaves = 2000; c.leafLen = 0.27f; c.leafWid = 0.18f; leaf = 0x7d9a3c; leaf2 = 0xb7c25a; bark = 0xcfc8b8;
    } else if (style == "willow") {
        c.height = 6.5f; c.trunkR = 0.24f; c.trunkLen = 0.6f; c.crownBase = 0.5f; c.count[0] = 7; c.count[1] = 5; c.count[2] = 4; c.angle[0] = 62; c.ratio[0] = 0.62f; c.ratio[1] = 0.7f; c.ratio[2] = 0.85f;
        c.up[0] = 0.35f; c.up[1] = -0.5f; c.up[2] = -1.6f; c.leafMode = 2; c.leafLen = 0.36f; c.leafWid = 0.1f; c.leaves = 1700; leaf = 0x6f8f3a; leaf2 = 0xa3b85a;
    } else if (style == "dead") {
        c.height = 5.5f; c.leaves = 0; c.count[0] = 6; c.count[2] = 2; c.wiggle = 0.55f; bark = 0x5a5148;
    } else if (style == "bush") {
        f32 s = j.f("size", 0.8f);
        c.height = s * 1.5f; c.trunkR = 0.03f + s * 0.012f; c.trunkLen = 0.6f; c.crownBase = 0.3f; c.levels = 1; c.count[0] = 5; c.angle[0] = 50; c.ratio[0] = 0.6f; c.up[0] = 0.4f;
        c.stems = 6; c.stemSpread = 0.75f; c.leaves = 230; c.leafLen = 0.19f + s * 0.06f; c.leafWid = 0.13f + s * 0.04f; c.wiggle = 0.4f;
        leaf = 0x4a6e36; leaf2 = 0x7d9440;
    } else if (style == "sakura") { leaf = 0xe7a3b8; leaf2 = 0xf7d2dc; bark = 0x3d2c25; c.height = 5.0f; c.angle[0] = 64; c.ratio[0] = 0.62f; c.crownBase = 0.3f; }
    else if (style == "maple") { leaf = 0xb5451f; leaf2 = 0xe08a2a; c.height = 5.5f; }
    if (style != "bush") {
        f32 h = j.f("height", c.height);
        c.trunkR *= h / c.height * (0.75f + 0.25f * h / c.height);
        c.height = h;
        if (style != "pine") { f32 k = msqrt(mmax(h / 6.0f, 0.25f)); c.leafLen *= k; c.leafWid *= k; }
    }
    if (j.has("branches")) c.count[0] = mclamp(j.i("branches", c.count[0]), 1, 60);
    if (j.has("leaves")) c.leaves = mclamp(j.i("leaves", c.leaves), 0, 20000);
    if (j.has("levels")) c.levels = mclamp(j.i("levels", c.levels), 1, 3);
    if (j.has("angle")) c.angle[0] = j.f("angle", c.angle[0]);
    if (j.has("droop")) for (auto& u : c.up) u -= j.f("droop", 0);
    if (j.has("wiggle")) c.wiggle = j.f("wiggle", c.wiggle);
    buildTreeCfg(m, j, in, c, col(j, "leaf", leaf), col(j, "leaf2", leaf2), col(j, "bark", bark));
    if (style == "bush") { in.solid = false; f32 s = j.f("size", 0.8f); in.box = {{-s * 0.5f, 0, -s * 0.5f}, {s * 0.5f, s * 0.6f, s * 0.5f}}; }
}

}  // namespace mo
