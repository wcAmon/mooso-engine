// 人物生成器（第二版）。做法和 Blender 的參數化人體工具（MPFB／MakeHuman）相同，只是全部用程式算：
//   1. 身體是一個很低面數、全四邊形的控制網格（樣板，428 個頂點），六種體型同一套拓撲，照身材參數混合、縮放；骨架跟著樣板走，
//      而且和 Kimodo 的 SOMA 骨架對得起來，所以 Kimodo 的動作可以直接用。
//   2. 服裝不是另外做的模型，而是「身體的哪一段往外推一層」：先沿著袖長、褲長、領口這些等值線把控制網格切開（Loop Cut），
//      再把選到的面往外推（Solidify）。權重直接抄身體的，所以怎麼動都不會穿幫；被緊身的衣服蓋住的皮膚直接刪掉。
//   3. 整個控制網格做 Catmull-Clark 細分（盔甲的邊用摺邊保持銳利），再烘焙環境遮蔽。細分幾次就是幾級細緻度，
//      同一份規格可以在瀏覽器裡用省的設定即時生成，也可以在算力夠的機器上用最高的設定。
#include "body.h"
#include "humanoid.h"

#include <string.h>

#include <unordered_map>

#include "poly.h"

namespace mo {

namespace {
enum { CH_TRUNK, CH_ARM_L, CH_ARM_R, CH_LEG_L, CH_LEG_R, CH_N };
enum Part : u8 { P_HEAD, P_NECK, P_CHEST, P_WAIST, P_PELVIS, P_SHOULDER, P_UARM, P_FARM, P_HAND, P_THIGH, P_SHIN, P_FOOT, P_COUNT };
const char* const PART_NAME[P_COUNT] = {"head", "neck", "chest", "waist", "pelvis", "shoulder", "upperArm", "foreArm", "hand", "thigh", "shin", "foot"};
const f32 ALL_LO = -50, ALL_HI = 50;

// 身體上的位置用「沿著哪一條鏈的哪裡」表示：
//   軀幹：0 頭頂 → 1 下巴 → 2 脖子根 → 3 胸廓下緣 → 4 骨盆上緣 → 5 胯下
//   手臂：0 肩關節 → 1 手肘 → 2 手腕 → 3 指尖
//   腿：  0 髖關節 → 1 膝蓋 → 2 腳踝 → 3 腳尖
struct Region {
    f32 lo[CH_N], hi[CH_N];
    std::function<f32(u32)> extra;          // 另外的條件：≥0 才算在裡面（髮際線、兜帽的臉部開口）
    Region() { for (int c = 0; c < CH_N; c++) { lo[c] = 1; hi[c] = 0; } }
    bool has(int c) const { return hi[c] > lo[c]; }
    Region& trunk(f32 a, f32 b) { lo[0] = a; hi[0] = b; return *this; }
    Region& arms(f32 a, f32 b, int sides = 3) { for (int s = 0; s < 2; s++) if (sides & (1 << s)) { lo[1 + s] = a; hi[1 + s] = b; } return *this; }
    Region& legs(f32 a, f32 b, int sides = 3) { for (int s = 0; s < 2; s++) if (sides & (1 << s)) { lo[3 + s] = a; hi[3 + s] = b; } return *this; }
};
struct Band { u8 c; f32 lo, hi; };

struct Garment {
    std::string type;
    Region reg;
    PMat mat, trim;
    std::vector<Band> bands;                // 滾邊的位置
    f32 trimW = 0;
    f32 thick = 0.006f;
    f32 flareArm = 0, armFrom = 0.25f;      // 袖子往袖口張開多少（公尺）
    f32 flareLeg = 0, legFrom = 0.2f;
    f32 drop = 0;                           // 袖子下緣垂下來多少
    f32 flareTop = 0;                       // 軀幹那一段的上緣往外張多少（立領）
    f32 sharp = 1.5f;                       // 邊緣的銳利程度（0 圓、9 永遠銳利）
    bool flatSole = false;                  // 鞋底不加厚（腳才不會陷進地面）
    bool keepUnder = false;                 // 不把底下的東西藏起來
    bool bind = false;                      // 束住底下的衣服（護臂、靴子、腰帶）：底下鬆的地方收緊
    bool hands = false;                     // 連手一起包住（手套）
    f32 skirt = 0, skirtWidth = 1, pleat = 0;   // 下襬：長度（0–1）、寬度、褶子的深度
    // 建好之後
    std::vector<f32> field;                 // extra 在每個控制頂點上的值
    std::vector<i32> shell, foot;           // 控制頂點 → 這一層外表面的頂點、邊緣接回底下那一層的頂點
    std::vector<u8> cover;                  // 控制網格的每個面有沒有蓋到（1 貼身、2 鬆的）
    std::vector<u8> inner;                  // 控制頂點周圍的面是不是全都被這一層貼身蓋住
    std::vector<f32> off, below;            // 這一層外表面離皮膚多遠、它底下那一層離皮膚多遠
    u16 m0 = 0, m1 = 0, m2 = 0, m3 = 0;     // 材質：本體、滾邊、鬆的部分（兩面都畫）、鬆的滾邊
    u32 f0 = 0, f1 = 0;                     // 這一層的面在 P 裡的範圍
};
struct RimRec { int g; u32 pf; u32 a, b; };

struct Build {
    Skeleton sk;
    BodyShape sh;
    f32 H = 1.75f, u = 1, hs = 1, hu = 0.26f;   // hu：下巴到頭頂
    int detail = 1;
    PolyMesh base;                          // 身體的控制網格
    std::vector<u8> chain, handFace;
    std::vector<f32> co[CH_N];
    std::vector<Vec3> bn;
    std::vector<Vec3> orig;                 // 控制頂點在「細分後的曲面」上的位置（fitLimit 往外推之前）
    std::vector<f32> acc;
    std::vector<i32> topInner;              // 每個控制頂點：最外面哪一層把它整個包住（-1 沒有）
    std::vector<std::vector<u32>> vertFaces;
    std::vector<Garment> gs;
    std::vector<RimRec> rims;
    std::unordered_map<u64, std::pair<i32, i32>> edgeFaces;
    PolyMesh P;                             // 最後的控制網格：皮膚＋每一層衣服＋手＋其他會細分的零件
    PolyMesh X;                             // 會細分的零件（髮束、肩甲、裙甲、披風），最後併進 P
    Mesher add;                             // 不細分的小零件（五官、盔纓、帶扣）
    RayScene baseRay;                       // 身體的控制網格（找表面位置用）
    RayScene coreRay;                       // 只有軀幹和腿（下襬要避開的東西；手垂在身側，不能算進去）
    std::vector<std::function<void(const RayScene&)>> late;   // 等整個人做好之後才貼上去的東西（要先知道表面在哪）
    std::vector<std::function<void(const RayScene&)>> lateX;  // 等衣甲的控制網格都做好之後才加的零件（披風：要披在所有東西外面）
    f32 hipRx = 0.17f, hipRzF = 0.11f, hipRzB = 0.12f;        // 骨盆最寬處的半寬、往前、往後
    Rgb8 hairCol{29, 22, 18};
    bool noseHidden = false;
    f32 jaw = 0.45f;                        // 下巴：0 尖、1 方
    PMat skinMat;
    Rgb8 skin{216, 180, 150};
    Vec3 headC, palm[2];
    f32 yHead = 0, yChestTop = 0, yChestBot = 0, yPelvisTop = 0, yCrotch = 0, chinY = 0, topY = 0;
    int handMat[2] = {-1, -1};
    f32 handPad[2] = {0, 0};
    bool mouthHidden = false, eyesHidden = false, earsHidden = false, browsHidden = false;
    u32 skinF1 = 0;

    static u64 ek(u32 a, u32 b) { return a < b ? ((u64)a << 32) | b : ((u64)b << 32) | a; }
    f32 trunkS(f32 y) const {
        if (y >= yHead) return 1 - 0.999f * (y - yHead) / mmax(topY - yHead, 1e-4f);
        if (y >= yChestTop) return 1 + (yHead - y) / (yHead - yChestTop);
        if (y >= yChestBot) return 2 + (yChestTop - y) / (yChestTop - yChestBot);
        if (y >= yPelvisTop) return 3 + (yChestBot - y) / (yChestBot - yPelvisTop);
        return 4 + (yPelvisTop - y) / (yPelvisTop - yCrotch);
    }
    f32 headAngle(Vec3 p) const { return matan2(mabs(p.x), -(p.z - headC.z)); }   // 0 正前方、π 正後方
    Vec3 headPt(f32 x, f32 y, f32 z) const { return Vec3(x * hu, chinY + y * hu, headC.z + z * hu); }   // 頭的座標：下巴 y=0、頭頂 y=1、臉朝 -z

    void makeBase();
    void cutField(std::vector<f32>& f, f32 iso, int newChain, const std::function<bool(u32, u32)>& allow, f32 snap);
    void cutAt(int c, f32 iso) { if (iso > ALL_LO + 1 && iso < ALL_HI - 1) cutField(co[c], iso, c, [this, c](u32 a, u32 b) { return chain[a] == c || chain[b] == c; }, 0.025f); }
    bool chainIn(const Garment& g, u32 v) const { int c = chain[v]; f32 x = co[c][v]; return g.reg.has(c) && x >= g.reg.lo[c] - 1e-4f && x <= g.reg.hi[c] + 1e-4f; }
    bool inside(const Garment& g, u32 v) const { return chainIn(g, v) && (g.field.empty() || g.field[v] >= -1e-4f); }
    bool inTrim(const Garment& g, const PFace& q) const {
        if (g.bands.empty()) return false;
        for (int k = 0; k < q.n; k++) {
            u32 v = q.v[k];
            bool ok = false;
            for (auto& b : g.bands) if (chain[v] == b.c && co[b.c][v] >= b.lo - 1e-4f && co[b.c][v] <= b.hi + 1e-4f) ok = true;
            if (!ok) return false;
        }
        return true;
    }
    void cutsFor(Garment& g);
    f32 thickAt(const Garment& g, u32 v, Vec3& shift) const;
    void tuck(int gi, const std::vector<u8>& used);
    void shell(int gi);
    void skirtExt(Garment& g, const std::vector<u32>& loop, const std::vector<i32>& fin);
    PSkin skirtSkin(Vec3 p) const;
    void fist(int side);
    void assemble();
    // 人形（機關人、骷髏…）：皮膚整個不畫，身體換成 humanoid.cpp 長出來的零件
    bool bare = false, bareFist = false;
    PMat fistMat;
    void measure(BodyMeasure& bm) const;
};

void Build::makeBase() {
    int nv = kitVerts(), nq = kitQuads();
    const BodyWarp& w = sk.warp;
    base.v.reserve(nv * 2);
    for (int i = 0; i < nv; i++) {
        PVert x;
        x.p = kitWarped(w, i);
        const u8* s = kitSkin(i);
        for (int k = 0; k < 3; k++) { x.s.j[k] = s[3 + k] ? s[k] : 0; x.s.w[k] = s[3 + k] / 255.0f; }
        x.s.j[3] = 0; x.s.w[3] = 0;
        x.src = i;
        base.v.push_back(x);
    }
    skinMat.c = skin; skinMat.hard = detail == 0 ? 62.0f : 180.0f;
    u16 m = base.mat(skinMat);
    for (int q = 0; q < nq; q++) { const u16* v = kitQuad(q); base.quad(v[0], v[1], v[2], v[3], m); }
    f64 vol = 0;
    for (auto& q : base.f) { Vec3 a = base.v[q.v[0]].p, b = base.v[q.v[1]].p, c = base.v[q.v[2]].p, d = base.v[q.v[3]].p; vol += dot(a, cross(b, c)) + dot(a, cross(c, d)); }
    if (vol < 0) base.flip();
    // 標記位置
    const Vec3* J = sk.rest;
    topY = 0; chinY = sk.chin.y;
    yCrotch = 1e9f;
    f32 zlo = 1e9f, zhi = -1e9f;
    for (auto& x : base.v) {
        topY = mmax(topY, x.p.y);
        if (x.s.j[0] == B_HIPS) yCrotch = mmin(yCrotch, x.p.y);
        if (x.s.j[0] == B_HEAD) { zlo = mmin(zlo, x.p.z); zhi = mmax(zhi, x.p.z); }
    }
    yHead = J[B_HEAD].y;
    yChestTop = mlerp(J[B_NECK].y, J[B_HEAD].y, 0.28f);
    yChestBot = mlerp(J[B_SPINE2].y, J[B_CHEST].y, 0.75f);
    yPelvisTop = mlerp(J[B_HIPS].y, J[B_SPINE].y, 0.4f);
    hu = topY - chinY;
    headC = {0, chinY + hu * 0.55f, (zlo + zhi) * 0.5f};
    // 臉型：樣板的下顎又寬又方，從眼睛往下收窄；後腦勺不動
    {
        f32 taper = mlerp(0.34f, 0.06f, jaw), eyeY = sk.eye.y - 0.02f * hu;
        for (auto& x : base.v) {
            if (x.s.j[0] != B_HEAD || x.p.y > eyeY) continue;
            f32 d = msat((eyeY - x.p.y) / (eyeY - chinY)), front = msmooth(0.30f * hu, -0.05f * hu, x.p.z - headC.z);
            x.p.x *= 1 - taper * d * mlerp(0.45f, 1.0f, front);
            x.p.z += 0.02f * hu * d * front * (1 - jaw);       // 下巴尖的時候稍微往後收
        }
    }
    chain.resize(nv);
    for (int c = 0; c < CH_N; c++) co[c].resize(nv);
    f32 handLen = 0.19f * w.M[B_HAND_L][0] * w.scale;
    for (int i = 0; i < nv; i++) {
        const PVert& x = base.v[i];
        int d = x.s.j[0];
        chain[i] = d >= B_UARM_L && d <= B_HAND_L ? CH_ARM_L : d >= B_UARM_R && d <= B_HAND_R ? CH_ARM_R : d >= B_THIGH_L && d <= B_TOE_L ? CH_LEG_L : d >= B_THIGH_R && d <= B_TOE_R ? CH_LEG_R : CH_TRUNK;
        co[0][i] = d == B_HEAD ? mclamp((topY - x.p.y) / hu, 0.0f, 0.995f) : mmax(trunkS(x.p.y), 1.0f);
        for (int s = 0; s < 2; s++) {
            int o = s ? 5 : 0, l = s ? 4 : 0;
            Vec3 du = J[B_FARM_L + o] - J[B_UARM_L + o], df = J[B_HAND_L + o] - J[B_FARM_L + o];
            f32 a;
            if (chain[i] == CH_ARM_L + s) {
                if (d == B_UARM_L + o) a = dot(x.p - J[B_UARM_L + o], du) / dot(du, du);
                else if (d == B_HAND_L + o) a = 2 + mmax(dot(x.p - J[B_HAND_L + o], norm(df)) / handLen, 0.02f);
                else a = 1 + dot(x.p - J[B_FARM_L + o], df) / dot(df, df);
            } else a = mmin(dot(x.p - J[B_UARM_L + o], du) / dot(du, du), 0.2f);
            co[1 + s][i] = a;
            Vec3 dt = J[B_SHIN_L + l] - J[B_THIGH_L + l], ds = J[B_FOOT_L + l] - J[B_SHIN_L + l];
            f32 g;
            if (chain[i] == CH_LEG_L + s) {
                if (d == B_THIGH_L + l) g = dot(x.p - J[B_THIGH_L + l], dt) / dot(dt, dt);
                else if (d == B_SHIN_L + l) g = 1 + dot(x.p - J[B_SHIN_L + l], ds) / dot(ds, ds);
                else g = 2.05f + 0.45f * msat((J[B_FOOT_L + l].y - x.p.y) / J[B_FOOT_L + l].y) + 0.45f * msat(-(x.p.z - J[B_FOOT_L + l].z) / sk.footLen);
            } else g = mmin(dot(x.p - J[B_THIGH_L + l], dt) / dot(dt, dt), 0.3f);
            co[3 + s][i] = g;
        }
    }
    for (int s = 0; s < 2; s++) { Vec3 d = sk.armDir[s]; palm[s] = norm(s ? Vec3(d.y, -d.x, 0) : Vec3(-d.y, d.x, 0)); }
    hipRx = hipRzF = hipRzB = 0;
    for (int i = 0; i < nv; i++) {
        if (chain[i] != CH_TRUNK || co[0][i] < 3.9f || co[0][i] > 4.75f) continue;
        Vec3 p = base.v[i].p;
        hipRx = mmax(hipRx, mabs(p.x)); hipRzF = mmax(hipRzF, -(p.z - J[B_HIPS].z)); hipRzB = mmax(hipRzB, p.z - J[B_HIPS].z);
    }
    baseRay.build(base);
    {
        PolyMesh core;
        core.v = base.v;
        for (auto& q : base.f) {
            bool arm = false;
            for (int k = 0; k < q.n; k++) if (chain[q.v[k]] == CH_ARM_L || chain[q.v[k]] == CH_ARM_R) arm = true;
            if (!arm) core.f.push_back(q);
        }
        coreRay.build(core);
    }
    orig.resize(nv);
    for (int i = 0; i < nv; i++) orig[i] = base.v[i].p;
    if (detail > 0) base.fitLimit(3);
}

void Build::cutField(std::vector<f32>& f, f32 iso, int newChain, const std::function<bool(u32, u32)>& allow, f32 snap) {
    auto onNew = [&](u32, u32 a, u32 b, f32 t) {
        chain.push_back(newChain >= 0 ? (u8)newChain : chain[a]);
        orig.push_back(lerp(orig[a], orig[b], t));
        for (int k = 0; k < CH_N; k++) if (&co[k] != &f) co[k].push_back(mlerp(co[k][a], co[k][b], t));
        for (auto& g : gs) if (!g.field.empty() && &g.field != &f) g.field.push_back(mlerp(g.field[a], g.field[b], t));
    };
    base.cut(f, iso, allow, onNew, snap);
}

void Build::cutsFor(Garment& g) {
    for (int c = 0; c < CH_N; c++) {
        if (!g.reg.has(c)) continue;
        cutAt(c, g.reg.lo[c]);
        cutAt(c, g.reg.hi[c]);
    }
    for (auto& b : g.bands) { cutAt(b.c, b.lo); cutAt(b.c, b.hi); }
    if (g.reg.extra) {
        size_t nv = base.v.size();
        g.field.resize(nv);
        for (size_t v = 0; v < nv; v++) g.field[v] = g.reg.extra((u32)v);
        Garment* gp = &g;
        cutField(g.field, 0, -1, [this, gp](u32 a, u32 b) { return chainIn(*gp, a) && chainIn(*gp, b); }, 0.03f);
    }
}

f32 Build::thickAt(const Garment& g, u32 v, Vec3& shift) const {
    f32 t = g.thick;
    int c = chain[v];
    f32 x = co[c][v];
    if (c == CH_ARM_L || c == CH_ARM_R) {
        if (g.flareArm > 0 || g.drop > 0) {
            f32 k = msat((x - g.armFrom) / mmax(mmin(g.reg.hi[c], 2.0f) - g.armFrom, 0.05f));
            t += g.flareArm * k;
            shift = Vec3(0, -1, 0) * (g.drop * k * k * (0.5f - 0.5f * bn[v].y));
        }
    } else if (c == CH_LEG_L || c == CH_LEG_R) {
        if (g.flareLeg > 0) t += g.flareLeg * msat((x - g.legFrom) / mmax(mmin(g.reg.hi[c], 2.0f) - g.legFrom, 0.05f));
        if (g.flatSole && x > 2.0f) t *= 1 - msat(-bn[v].y * 1.3f);
    } else if (g.flareTop > 0) t += g.flareTop * msat((g.reg.hi[0] - x) / mmax(g.reg.hi[0] - g.reg.lo[0], 0.05f));
    return t;
}

// 束住底下的衣服：這一層蓋到的地方，底下每一層都收回它原本的厚度（把袖子、褲管張開的部分塞進護臂、靴子裡）
void Build::tuck(int gi, const std::vector<u8>& used) {
    for (size_t v = 0; v < used.size(); v++) {
        if (!used[v]) continue;
        f32 run = 0;
        bool moved = false;
        for (int h = 0; h < gi; h++) {
            Garment& o = gs[h];
            if (o.shell.empty() || o.shell[v] < 0) continue;
            f32 d = mmin(o.off[v] - o.below[v], o.thick);
            f32 nb = run;
            run += d;
            if (mabs(run - o.off[v]) > 1e-5f || mabs(nb - o.below[v]) > 1e-5f) {
                moved = true;
                o.off[v] = run; o.below[v] = nb;
                P.v[o.shell[v]].p = base.v[v].p + bn[v] * run;
                if (o.foot[v] >= 0) P.v[o.foot[v]].p = base.v[v].p + bn[v] * nb;
            }
        }
        if (moved) acc[v] = run;
    }
}

PSkin Build::skirtSkin(Vec3 p) const {
    const Vec3* R = sk.rest;
    f32 hipY = R[B_THIGH_L].y, kneeY = R[B_SHIN_L].y;
    if (sk.skirtRig) {
        // 有下襬骨頭：骨盆 → 上節（髖關節以下很快就全部交給它，免得大腿一抬布料落後）→ 膝蓋以下交給下節；
        // 左右照 x 分、前後照繞著身體的方向分，中間都是平滑過渡
        const f32 w = msmooth(-0.04f * H, 0.07f * H, hipY - p.y);
        const f32 lower = msmooth(-0.035f * H, 0.035f * H, kneeY - p.y);
        // 正中間那一條交給「中間」的骨頭（它跟著比較前面的那條腿），兩邊各自跟自己那條腿。
        // 控制網格在正面只有一排頂點在正中間，細分之後左右的過渡帶會寬到十幾公分；
        // 中間有自己的骨頭，往前的那條腿上面的布才不會被另一條腿拖住
        const f32 cen = 1 - msmooth(0.0f, 0.9f * R[B_THIGH_R].x, mabs(p.x));
        const f32 sw[3] = {p.x < 0 ? 1 - cen : 0, p.x < 0 ? 0 : 1 - cen, cen};
        const f32 rx = p.x, rz = p.z - R[B_THIGH_L].z, rl = msqrt(rx * rx + rz * rz);
        const f32 back = rl > 1e-5f ? msmooth(-0.55f, 0.55f, rz / rl) : 0.5f;
        PSkinAcc a;
        a.add(B_HIPS, 1 - w);
        for (int s = 0; s < 3; s++) for (int b = 0; b < 2; b++) for (int l = 0; l < 2; l++)
            a.add(Skeleton::skirtBone(s, b, l), w * sw[s] * (b ? back : 1 - back) * (l ? lower : 1 - lower));
        return a.get();
    }
    f32 right = msmooth(-0.05f * H, 0.05f * H, p.x);
    f32 hemT = msat((hipY + 0.06f * H - p.y) / (0.22f * H));
    f32 low = msat((kneeY - p.y) / (0.2f * H));
    f32 leg = msmooth(0.1f, 0.6f, hemT) * 0.9f, shinW = leg * low * 0.8f, thighW = leg - shinW;
    PSkinAcc a;
    a.add(B_HIPS, 1 - leg);
    a.add(B_THIGH_L, thighW * (1 - right)); a.add(B_THIGH_R, thighW * right);
    a.add(B_SHIN_L, shinW * (1 - right)); a.add(B_SHIN_R, shinW * right);
    return a.get();
}

// 下襬：從衣服在骨盆上的那一圈邊緣往下垂，不跟著腿的形狀
void Build::skirtExt(Garment& g, const std::vector<u32>& loop, const std::vector<i32>&) {
    size_t n = loop.size();
    f32 yTop = 0, zc = 0;
    for (u32 v : loop) { yTop += P.v[g.shell[v]].p.y; zc += P.v[g.shell[v]].p.z; }
    yTop /= n; zc /= n;
    f32 hipY = sk.rest[B_THIGH_L].y;
    f32 yHem = mmax(hipY - g.skirt * (hipY - 0.02f * H), 0.03f * H);
    f32 drop = yTop - yHem;
    if (drop < 0.03f * H) return;
    int m = mclamp((int)(drop / (0.075f * H) + 0.5f), 2, 10);
    bool trim = g.trimW > 0;
    f32 tTrim = trim ? 1 - mclamp(g.trimW * 0.8f * 0.25f * H / drop, 0.04f, 0.3f) : 2;
    std::vector<f32> ts;
    for (int k = 1; k <= m; k++) { f32 t = (f32)k / m; if (trim && t > tTrim - 0.5f / m && k < m) continue; ts.push_back(t); }
    if (trim) { ts.insert(ts.end() - 1, tTrim); }
    std::vector<u32> prev(n), cur(n);
    std::vector<f32> push(n, 0);
    for (size_t i = 0; i < n; i++) prev[i] = (u32)g.shell[loop[i]];
    f32 spread = drop * 0.16f * g.skirtWidth + 0.006f * H;
    f32 tp = 0;
    for (size_t k = 0; k < ts.size(); k++) {
        f32 t = ts[k];
        for (size_t i = 0; i < n; i++) {
            const PVert& q = P.v[g.shell[loop[i]]];
            Vec3 r(q.p.x, 0, q.p.z - zc);
            f32 rl = len2(r) > 1e-10f ? len(r) : 1;
            Vec3 rd = r * (1 / rl);
            PVert x = q;
            f32 e = t * (0.35f + 0.65f * t);          // 先直直垂下來，越往下張得越開
            x.p = Vec3(q.p.x, q.p.y + (yHem - q.p.y) * t, q.p.z) + rd * (spread * e);
            {   // 布從最凸的地方直直垂下：這個高度的身體有多寬，下襬至少要在它外面
                f32 yPrev = q.p.y + (yHem - q.p.y) * tp;
                for (int h = 1; h <= 4; h++) for (int a = -2; a <= 2; a++) {     // 上一圈到這一圈之間、兩個頂點之間也要量（臀部最凸的地方不一定剛好在頂點上）
                    f32 an = a * 0.13f, ca = mcos(an), sa = msin(an);
                    Vec3 d2(rd.x * ca + rd.z * sa, 0, rd.z * ca - rd.x * sa);
                    Vec3 o = Vec3(0, mlerp(yPrev, x.p.y, h * 0.25f), zc) + d2 * (0.9f * H);
                    f32 hitT = coreRay.hit(o, d2 * -1.0f, 0, 0.9f * H);
                    if (hitT < 0.9f * H) push[i] = mmax(push[i], ((0.9f * H - hitT) + acc[loop[i]] + 0.010f * u) * 1.05f - (rl + spread * e));
                }
                x.p = x.p + rd * push[i];
            }
            // 從衣服那一圈的權重過渡到下襬的權重；有下襬骨頭時五、六公分內就換完（上面那一段要跟得上大腿）
            x.s = skinLerp(q.s, skirtSkin(x.p), sk.skirtRig ? msmooth(0.0f, 0.035f * H, q.p.y - x.p.y) : msmooth(0.0f, 0.4f, t));
            x.src = -1;
            x.a = t; x.b = g.pleat;
            cur[i] = (u32)P.v.size();
            P.v.push_back(x);
        }
        u16 mat = trim && tp >= tTrim - 1e-4f ? g.m3 : g.m2;
        for (size_t i = 0; i < n; i++) { size_t j = (i + 1) % n; PFace f; f.n = 4; f.v[0] = prev[j]; f.v[1] = prev[i]; f.v[2] = cur[i]; f.v[3] = cur[j]; f.mat = mat; f.root = (u32)P.f.size(); P.f.push_back(f); }
        prev = cur;
        tp = t;
    }
    // 下緣往內折一點，看得出布的厚度
    for (size_t i = 0; i < n; i++) {
        PVert x = P.v[prev[i]];
        Vec3 r(x.p.x, 0, x.p.z - zc);
        x.p = x.p - norm(r) * mmin(0.007f * u, g.thick * 1.2f) + Vec3(0, 0.004f * u, 0);
        cur[i] = (u32)P.v.size();
        P.v.push_back(x);
    }
    for (size_t i = 0; i < n; i++) { size_t j = (i + 1) % n; PFace f; f.n = 4; f.v[0] = prev[j]; f.v[1] = prev[i]; f.v[2] = cur[i]; f.v[3] = cur[j]; f.mat = trim ? g.m3 : g.m2; f.root = (u32)P.f.size(); P.f.push_back(f); P.crease(prev[i], prev[j], 2); }
}

void Build::shell(int gi) {
    Garment& g = gs[gi];
    size_t nv = base.v.size(), nf = base.f.size();
    g.cover.assign(nf, 0);
    g.shell.assign(nv, -1); g.foot.assign(nv, -1);
    g.off.assign(nv, 0); g.below.assign(nv, 0);
    std::vector<u8> used(nv, 0);
    bool any = false;
    for (size_t f = 0; f < nf; f++) {
        const PFace& q = base.f[f];
        if (handFace[f]) continue;
        bool in = true;
        for (int k = 0; k < q.n && in; k++) in = inside(g, q.v[k]);
        if (!in) continue;
        g.cover[f] = 1; any = true;
        for (int k = 0; k < q.n; k++) used[q.v[k]] = 1;
    }
    if (g.hands) for (int s = 0; s < 2; s++) if (g.reg.has(1 + s)) { handMat[s] = gi; handPad[s] = g.thick; }
    if (!any) return;
    if (g.bind) tuck(gi, used);
    PMat l = g.mat;
    g.m0 = P.mat(l);
    g.m1 = P.mat(g.trim);
    l.twoSided = true; g.m2 = P.mat(l);
    l = g.trim; l.twoSided = true; g.m3 = P.mat(l);
    std::vector<f32> th(nv, 0);
    for (size_t v = 0; v < nv; v++) {
        if (!used[v]) continue;
        Vec3 shift(0);
        th[v] = thickAt(g, (u32)v, shift);
        g.below[v] = acc[v];
        g.off[v] = acc[v] + th[v];
        PVert x = base.v[v];
        x.p = x.p + bn[v] * g.off[v] + shift;
        x.src = (i32)v;
        if (g.type == "hair") x.b = -g.thick * 0.3f;       // 細分之後照髮流做出一束一束的起伏
        g.shell[v] = (i32)P.v.size();
        P.v.push_back(x);
    }
    for (size_t v = 0; v < nv; v++) if (used[v]) acc[v] = g.off[v];
    g.f0 = (u32)P.f.size();
    const f32 LOOSE = 0.012f;
    for (size_t f = 0; f < nf; f++) {
        if (!g.cover[f]) continue;
        PFace q = base.f[f];
        bool loose = false;
        for (int k = 0; k < q.n; k++) if (th[q.v[k]] - g.thick > LOOSE) loose = true;
        bool tr = inTrim(g, q);
        for (int k = 0; k < q.n; k++) q.v[k] = (u32)g.shell[q.v[k]];
        q.mat = loose ? (tr ? g.m3 : g.m2) : (tr ? g.m1 : g.m0);
        q.root = (u32)f; q.hidden = false;
        P.f.push_back(q);
        if (loose) g.cover[f] = 2;
    }
    g.f1 = (u32)P.f.size();
    // 哪些頂點被這一層整個包住：底下的面只有在四個角都被包住時才刪掉。
    // （邊緣那一排要留著：細分之後頂點會沿著表面滑動，刪到邊緣會露出一條縫）
    g.inner.assign(nv, 0);
    if (!g.keepUnder) for (size_t v = 0; v < nv; v++) {
        if (!used[v]) continue;
        bool all = true;
        for (u32 f : vertFaces[v]) if (g.cover[f] != 1 && !handFace[f]) { all = false; break; }
        if (all) { g.inner[v] = 1; topInner[v] = gi; }
    }
    // 邊緣：蓋到的面和沒蓋到的面之間的邊，照蓋到的那個面的方向排成一圈一圈
    struct BE { u32 b; i32 fin, fout; u16 mat; bool usedE = false; };
    std::unordered_map<u32, std::vector<BE>> out;
    u32 pf = g.f0;
    for (size_t f = 0; f < nf; f++) {
        if (!g.cover[f]) continue;
        const PFace& q = base.f[f];
        u16 mat = P.f[pf++].mat;
        for (int k = 0; k < q.n; k++) {
            u32 a = q.v[k], b = q.v[(k + 1) % q.n];
            auto it = edgeFaces.find(ek(a, b));
            i32 other = -1;
            if (it != edgeFaces.end()) other = it->second.first == (i32)f ? it->second.second : it->second.first;
            if (other >= 0 && g.cover[other]) continue;
            out[a].push_back({b, (i32)f, other, mat});
        }
    }
    // 兩圈邊緣碰在一起的頂點（短褲兩個褲管在胯下相接的那一點）細分時不會動，所以不能放在「往外推過」的位置上
    for (auto& kv : out) if (kv.second.size() >= 2) {
        u32 v = kv.first;
        Vec3 shift(0);
        thickAt(g, v, shift);
        P.v[g.shell[v]].p = orig[v] + bn[v] * g.off[v] + shift;
    }
    for (auto& kv : out) {
        for (size_t e0 = 0; e0 < kv.second.size(); e0++) {
            if (kv.second[e0].usedE) continue;
            std::vector<u32> loop;
            std::vector<i32> fin, fouts;
            std::vector<u16> mats;
            u32 a = kv.first;
            BE* e = &kv.second[e0];
            for (int guard = 0; guard < 100000; guard++) {
                e->usedE = true;
                loop.push_back(a); fin.push_back(e->fin); fouts.push_back(e->fout); mats.push_back(e->mat);
                a = e->b;
                auto it = out.find(a);
                e = nullptr;
                if (it != out.end()) for (auto& c : it->second) if (!c.usedE) { e = &c; break; }
                if (!e) break;
            }
            size_t n = loop.size();
            bool closed = a == loop[0];
            if (n < 2) continue;
            // 這一圈是下襬的起點嗎
            bool ext = g.skirt > 0 && closed && n >= 6;
            f32 looseAvg = 0;
            for (u32 v : loop) { if (chain[v] != CH_TRUNK || mabs(co[0][v] - g.reg.hi[0]) > 2e-3f) ext = false; looseAvg += th[v] - g.thick; }
            looseAvg /= n;
            if (ext) { skirtExt(g, loop, fin); continue; }
            size_t ne = closed ? n : n - 1;
            if (looseAvg > 0.008f) {
                // 鬆的開口（袖口、褲管）：邊緣往內折一小段
                std::vector<u32> lip(n);
                for (size_t i = 0; i < n; i++) {
                    u32 v = loop[i];
                    PVert x = P.v[g.shell[v]];
                    x.p = x.p - bn[v] * mmin(0.006f * u, th[v] * 0.5f);
                    x.src = -1;
                    lip[i] = (u32)P.v.size();
                    P.v.push_back(x);
                }
                for (size_t i = 0; i < ne; i++) {
                    size_t j = (i + 1) % n;
                    PFace f; f.n = 4; f.v[0] = (u32)g.shell[loop[j]]; f.v[1] = (u32)g.shell[loop[i]]; f.v[2] = lip[i]; f.v[3] = lip[j]; f.mat = mats[i]; f.root = (u32)P.f.size();
                    P.f.push_back(f);
                    P.crease((u32)g.shell[loop[i]], (u32)g.shell[loop[j]], 2);
                }
                continue;
            }
            for (size_t i = 0; i < n; i++) {
                u32 v = loop[i];
                if (g.foot[v] >= 0) continue;
                PVert x = base.v[v];
                x.p = x.p + bn[v] * g.below[v];
                x.src = -1;
                g.foot[v] = (i32)P.v.size();
                P.v.push_back(x);
            }
            for (size_t i = 0; i < ne; i++) {
                size_t j = (i + 1) % n;
                u32 va = loop[i], vb = loop[j];
                PFace f; f.n = 4; f.v[0] = (u32)g.shell[vb]; f.v[1] = (u32)g.shell[va]; f.v[2] = (u32)g.foot[va]; f.v[3] = (u32)g.foot[vb]; f.mat = mats[i]; f.root = (u32)P.f.size();
                rims.push_back({gi, (u32)P.f.size(), va, vb});
                P.f.push_back(f);
                if (g.sharp > 0) P.crease((u32)g.shell[va], (u32)g.shell[vb], g.sharp);
            }
        }
    }
}

// 握起來的拳頭（在握點的座標裡做：手指的方向、手背、虎口）。左右手共用同一組數字，右手自動鏡射
void Build::fist(int side) {
    f32 k = sk.warp.M[B_HAND_L][0] * sk.warp.scale;
    Vec3 o = sk.grip[side], fw = sk.armDir[side], pm = palm[side], th(0, 0, -1);
    int hb = side ? B_HAND_R : B_HAND_L, fa = side ? B_FARM_R : B_FARM_L, tw = side ? B_TWIST_R : B_TWIST_L;
    f32 pad = handPad[side];
    auto T = [&](f32 x, f32 y, f32 z) { return o + fw * ((x - 0.085f) * k) + pm * (-(y + 0.028f) * k) + th * ((z - 0.004f) * k); };
    PMat m = skinMat;
    if (bare) m = fistMat;
    if (handMat[side] >= 0) { m = gs[handMat[side]].mat; m.twoSided = false; }
    if (detail == 0) m.hard = 62;
    PSkin sh, sw;
    sh.one(hb);
    sw.j[0] = (u8)fa; sw.j[1] = (u8)tw; sw.w[0] = 0.5f; sw.w[1] = 0.5f;
    f32 e = pad / mmax(k, 1e-3f);
    auto piece = [&](const std::vector<std::vector<Vec3>>& rs, bool wrist) {
        PolyMesh q;
        u16 mi = q.mat(m);
        u32 b = q.rings(rs, sh, mi, true, true, true);
        if (wrist) for (size_t i = 0; i < rs[0].size(); i++) q.v[b + i].s = sw;
        f64 vol = 0;
        for (auto& f : q.f) { Vec3 a = q.v[f.v[0]].p, bb = q.v[f.v[1]].p, c = q.v[f.v[2]].p; vol += dot(a, cross(bb, c)); if (f.n == 4) vol += dot(a, cross(c, q.v[f.v[3]].p)); }
        if (vol < 0) q.flip();
        P.append(q);
    };
    // 手腕到指節
    const f32 sec[6][4] = {{-0.050f, 0.019f, -0.021f, 0.024f}, {-0.012f, 0.022f, -0.026f, 0.030f}, {0.030f, 0.026f, -0.040f, 0.040f}, {0.085f, 0.022f, -0.052f, 0.046f}, {0.122f, 0.004f, -0.058f, 0.043f}, {0.128f, -0.030f, -0.066f, 0.040f}};
    std::vector<std::vector<Vec3>> rs;
    for (auto& s : sec) {
        f32 x = s[0], top = s[1] + e, bot = s[2] - e, w = s[3] + e, mid = (top + bot) * 0.5f;
        rs.push_back({T(x, top, -w * 0.72f), T(x, top, w * 0.72f), T(x, mid, w), T(x, bot, w * 0.8f), T(x, bot, -w * 0.8f), T(x, mid, -w)});
    }
    piece(rs, true);
    // 捲回來的手指
    rs.clear();
    rs.push_back({T(0.112f, -0.050f, -0.036f - e), T(0.112f, -0.050f, 0.036f + e), T(0.112f, -0.078f - e, 0.034f + e), T(0.112f, -0.078f - e, -0.034f - e)});
    rs.push_back({T(0.062f, -0.052f, -0.034f - e), T(0.062f, -0.052f, 0.034f + e), T(0.062f, -0.076f - e, 0.032f + e), T(0.062f, -0.076f - e, -0.032f - e)});
    piece(rs, false);
    // 拇指
    rs.clear();
    rs.push_back({T(0.030f, -0.012f, 0.030f), T(0.030f, -0.012f, 0.056f + e), T(0.030f, -0.040f, 0.054f + e), T(0.030f, -0.040f, 0.030f)});
    rs.push_back({T(0.082f, -0.050f, 0.036f), T(0.082f, -0.050f, 0.060f + e), T(0.082f, -0.080f - e, 0.056f + e), T(0.082f, -0.080f - e, 0.034f)});
    piece(rs, false);
}

void Build::measure(BodyMeasure& bm) const {
    bm.sk = &sk; bm.sh = sh; bm.u = u; bm.hu = hu; bm.detail = detail;
    bm.handK = sk.warp.M[B_HAND_L][0] * sk.warp.scale;
    bm.headC = headC; bm.palm[0] = palm[0]; bm.palm[1] = palm[1];
    bm.yS[0] = topY; bm.yS[1] = yHead; bm.yS[2] = yChestTop; bm.yS[3] = yChestBot; bm.yS[4] = yPelvisTop; bm.yS[5] = yCrotch;
    size_t n = orig.size();
    bm.p = orig;
    bm.chain.assign(chain.begin(), chain.begin() + n);
    bm.co.resize(n);
    for (size_t i = 0; i < n; i++) bm.co[i] = co[chain[i]][i];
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
PMat makeMat(u8 kind, Rgb8 c) { PMat m; m.kind = kind; m.c = c; matDefaults(kind, m.rough, m.metal); return m; }
PMat pieceMat(const Build& B, const Json& j, u8 kind, u32 color) {
    PMat m = makeMat(matKind(j, kind), j.color("color", hexrgb(color)));
    if (j.has("rough")) m.rough = (u8)(msat(j["rough"].f()) * 255);
    if (j.has("metal")) m.metal = (u8)(msat(j["metal"].f()) * 255);
    if (B.detail == 0) m.hard = 62;
    return m;
}
Rgb8 shade(Rgb8 c, f32 k) { return {(u8)mclamp(c.r * k, 0.0f, 255.0f), (u8)mclamp(c.g * k, 0.0f, 255.0f), (u8)mclamp(c.b * k, 0.0f, 255.0f)}; }

void orientOut(PolyMesh& q) {
    f64 vol = 0;
    for (auto& f : q.f) { Vec3 a = q.v[f.v[0]].p, b = q.v[f.v[1]].p, c = q.v[f.v[2]].p; vol += dot(a, cross(b, c)); if (f.n == 4) vol += dot(a, cross(c, q.v[f.v[3]].p)); }
    if (vol < 0) q.flip();
}
// 沿著中心線長出一條管子（控制網格，之後會細分）：髮束、馬尾、帶子。rad(t)：半徑；flat：斷面壓扁的比例；wide：斷面比較寬的方向
void polyTube(PolyMesh& m, const std::vector<Vec3>& ctl, int div, const std::function<f32(f32)>& rad, f32 flat, Vec3 wide, int seg, const std::function<PSkin(f32)>& sk, u16 mat) {
    int n = div + 1;
    std::vector<Vec3> c(n);
    for (int i = 0; i < n; i++) c[i] = spline(ctl, i / (f32)div);
    std::vector<std::vector<Vec3>> rs(n);
    std::vector<PSkin> ss(n);
    Vec3 w = wide;
    for (int i = 0; i < n; i++) {
        Vec3 t = norm(c[mmin(n - 1, i + 1)] - c[mmax(0, i - 1)]);
        w = w - t * dot(w, t);
        if (len2(w) < 1e-8f) w = perp(t);
        w = norm(w);
        Vec3 b = cross(t, w);
        f32 r = rad(i / (f32)div);
        for (int k = 0; k < seg; k++) { f32 a = k * TAU / seg; rs[i].push_back(c[i] + (w * mcos(a) + b * (msin(a) * flat)) * r); }
        ss[i] = sk(i / (f32)div);
    }
    PolyMesh q;
    q.mats = m.mats;
    u32 b0 = q.rings(rs, ss[0], mat, true, true, true);
    for (int i = 0; i < n; i++) for (int k = 0; k < seg; k++) q.v[b0 + i * seg + k].s = ss[i];
    q.v[b0 + n * seg].s = ss[0];
    q.v[b0 + n * seg + 1].s = ss[n - 1];
    orientOut(q);
    q.mats.clear();
    u32 v0 = (u32)m.v.size();
    for (auto& x : q.v) m.v.push_back(x);
    for (auto f : q.f) { for (int k = 0; k < f.n; k++) f.v[k] += v0; f.root = (u32)m.f.size(); m.f.push_back(f); }
}
// 一片弧形的板子（肩甲、裙甲的甲片）：rows[k][i] 是第 k 排第 i 個點；最後一排到前一排之間用滾邊的材質。加上厚度
void polyPlate(PolyMesh& m, const std::vector<std::vector<Vec3>>& rows, Vec3 outDir, const std::function<PSkin(Vec3)>& sk, u16 mat, u16 trimMat, u16 underMat, f32 thick, f32 sharp) {
    PolyMesh q;
    q.mats = m.mats;
    size_t n = rows[0].size();
    for (auto& r : rows) for (auto& p : r) q.vert(p, sk(p));
    for (size_t k = 0; k + 1 < rows.size(); k++)
        for (size_t i = 0; i + 1 < n; i++) q.quad((u32)(k * n + i), (u32)(k * n + i + 1), (u32)((k + 1) * n + i + 1), (u32)((k + 1) * n + i), k + 2 == rows.size() && rows.size() > 2 ? trimMat : mat);
    const PFace& f = q.f[q.f.size() / 2];
    if (dot(cross(q.v[f.v[2]].p - q.v[f.v[0]].p, q.v[f.v[3]].p - q.v[f.v[1]].p), outDir) < 0) q.flip();
    if (thick > 0) { q.solidify(thick, underMat); for (auto& c : q.creases) c.s = sharp; }
    q.mats.clear();
    u32 v0 = (u32)m.v.size(), f0 = (u32)m.f.size();
    for (auto& x : q.v) m.v.push_back(x);
    for (auto f2 : q.f) { for (int k = 0; k < f2.n; k++) f2.v[k] += v0; f2.root += f0; m.f.push_back(f2); }
    for (auto& c : q.creases) m.creases.push_back({c.a + v0, c.b + v0, c.s});
}

// 頭髮：頭皮上的一層（髮際線在前面高、兩側到耳朵上緣、後面到後頸），再照髮型加髮束
void addHair(Build& B, const Json& j) {
    std::string style = j.str("style", "short");
    B.hairCol = j.color("color", hexrgb(0x1d1612));
    if (style == "bald" || style == "none") return;
    f32 hu = B.hu;
    Garment G;
    G.type = "hair";
    G.mat = makeMat(K_HAIR, B.hairCol);
    if (B.detail == 0) G.mat.hard = 62;
    G.trim = G.mat;
    bool lng = style == "long" || style == "ponytail" || style == "bob" || style == "braid" || style == "bun";
    f32 front = j.f("hairline", 0.27f), side = style == "bob" || style == "long" ? 0.74f : lng ? 0.60f : 0.50f, back = style == "bob" ? 0.95f : lng ? 0.88f : 0.78f;
    G.thick = (style == "bob" || style == "long" ? 0.075f : style == "spiky" ? 0.06f : 0.055f) * hu;
    G.sharp = 1.0f;
    G.reg.trunk(ALL_LO, 0.999f);
    Build* b = &B;
    G.reg.extra = [b, front, side, back](u32 v) {
        f32 phi = b->headAngle(b->base.v[v].p);
        f32 line = mlerp(mlerp(front, side, msmooth(0.55f, 1.2f, phi)), back, msmooth(1.7f, 2.4f, phi));
        return line - b->co[0][v];
    };
    if (style == "bob" || style == "long") B.earsHidden = true;
    B.gs.insert(B.gs.begin(), std::move(G));
    PolyMesh& X = B.X;
    PMat hm = makeMat(K_HAIR, B.hairCol);
    if (B.detail == 0) hm.hard = 62;
    u16 m = X.mat(hm);
    PSkin head, chest;
    head.one(B_HEAD); chest.one(B_CHEST);
    auto hsk = [head](f32) { return head; };
    auto down = [head, chest](f32 t) { return skinLerp(head, chest, msmooth(0.3f, 0.9f, t) * 0.85f); };
    int seg = B.detail == 0 ? 5 : 8;
    Vec3 wx(1, 0, 0);
    if (style == "topknot") polyTube(X, {B.headPt(0, 0.97f, 0.02f), B.headPt(0, 1.10f, 0.05f), B.headPt(0, 1.21f, 0.09f)}, 3, [hu](f32 t) { return hu * (0.055f + 0.055f * msin(t * PI)); }, 1, wx, seg, hsk, m);
    else if (style == "bun") {
        polyTube(X, {B.headPt(0, 0.80f, 0.34f), B.headPt(0, 0.90f, 0.52f), B.headPt(0, 1.00f, 0.70f)}, 3, [hu](f32 t) { return hu * (0.08f + 0.15f * msin(t * PI)); }, 1, wx, seg, hsk, m);
        if (j.boolean("pin", true)) {      // 髮簪
            B.add.bone(B_HEAD).col(j.color("pinColor", hexrgb(0xc9a45a))).mat(K_GOLD, 0.35f, 1);
            MeshTubeOpt to; to.seg = 5;
            B.add.tube({B.headPt(-0.34f, 0.86f, 0.50f), B.headPt(0.34f, 0.94f, 0.54f)}, [hu](f32 t) { return hu * (0.012f + 0.014f * msat(1 - t * 6)); }, to);
        }
    }
    else if (style == "ponytail") polyTube(X, {B.headPt(0, 0.88f, 0.34f), B.headPt(0, 0.90f, 0.58f), B.headPt(0, 0.62f, 0.80f), B.headPt(0, 0.10f, 0.84f), B.headPt(0, -0.45f, 0.74f)}, 6, [hu](f32 t) { return hu * (0.105f - 0.075f * t); }, 0.75f, wx, seg, down, m);
    else if (style == "long") polyTube(X, {B.headPt(0, 0.45f, 0.36f), B.headPt(0, 0.05f, 0.50f), B.headPt(0, -0.50f, 0.50f), B.headPt(0, -1.0f, 0.44f)}, 5, [hu](f32 t) { return hu * (0.36f - 0.10f * t); }, 0.26f, wx, seg, down, m);
    else if (style == "braid") polyTube(X, {B.headPt(0, 0.30f, 0.44f), B.headPt(0, -0.2f, 0.54f), B.headPt(0, -0.8f, 0.50f), B.headPt(0, -1.3f, 0.44f)}, 9, [hu](f32 t) { return hu * (0.09f - 0.045f * t) * (1 + 0.22f * mcos(t * 9 * PI)); }, 0.8f, wx, seg, down, m);
    else if (style == "spiky") {
        for (int i = 0; i < 9; i++) {
            f32 a = i * 2.39996f, e = 0.35f + 0.12f * (i % 3);
            Vec3 d = norm(Vec3(mcos(a) * mcos(e), msin(e) + 0.25f, msin(a) * mcos(e) + 0.15f));
            Vec3 c = B.headPt(0, 0.60f, 0.0f);
            polyTube(X, {c + d * (0.36f * hu), c + d * (0.62f * hu)}, 2, [hu](f32 t) { return hu * 0.105f * (1 - 0.9f * t); }, 1, wx, 5, hsk, m);
        }
    }
    if (j.boolean("bangs", style == "bob" || style == "long")) {
        // 一整片瀏海：一條橫跨額頭、貼著頭的表面走的扁平髮片（上下寬、前後薄），中間長一點、往兩邊收。
        // 不做成一束一束：分開的髮束在和膚色對比大的時候像貼在額頭上的一排線
        auto at = [&](f32 x, f32 y, f32 lift) {
            Vec3 o(x * hu, B.chinY + y * hu, B.headC.z - 0.8f * hu);
            f32 t = B.baseRay.hit(o, Vec3(0, 0, 1), 0, hu);
            return Vec3(o.x, o.y, o.z + t - lift * hu);
        };
        std::vector<Vec3> path;
        for (int i = -4; i <= 4; i++) { f32 x = i * 0.075f; path.push_back(at(x, 0.725f - 0.05f * (x * x) / 0.09f, 0.05f)); }
        polyTube(X, path, 10, [hu](f32 t) { return hu * (0.085f + 0.035f * msin(t * PI)); }, 0.24f, Vec3(0, 1, 0), 6, hsk, m);
    }
}

// 五官：等整個人做好之後，照臉的表面貼上去
void addFace(Build& B, const Json& j, const RayScene& rs, bool simple) {
    Mesher& m = B.add;
    m.bone(B_HEAD);
    f32 hu = B.hu;
    auto front = [&](f32 x, f32 y, f32& z) {
        Vec3 o(x * hu, B.chinY + y * hu, B.headC.z - 0.8f * hu);
        f32 t = rs.hit(o, Vec3(0, 0, 1), 0, hu);
        z = o.z + t;
        return t < hu;
    };
    auto nrm = [&](Vec3 p) { Vec3 d = p - B.headC; return norm(Vec3(d.x / 0.09f, d.y / 0.25f, d.z / 0.144f)); };
    // 貼在臉上的多邊形：pts 是頭的座標（下巴 y=0、頭頂 y=1），深度跟著臉的表面走
    auto patch = [&](const std::vector<Vec2>& pts, Rgb8 col, u8 kind, f32 rough, f32 lift, f32 glow = 0) {
        Vec2 c(0, 0);
        for (auto& p : pts) c = c + p;
        c = c * (1.0f / pts.size());
        std::vector<Vec3> P;
        f32 z;
        if (!front(c.x, c.y, z)) return;
        P.push_back(Vec3(c.x * hu, B.chinY + c.y * hu, z - lift * hu));
        for (auto& p : pts) { if (!front(p.x, p.y, z)) return; P.push_back(Vec3(p.x * hu, B.chinY + p.y * hu, z - lift * hu)); }
        if (glow > 0) m.glow((u32)col.r << 16 | (u32)col.g << 8 | col.b, glow); else m.col(col).mat(kind, rough);
        std::vector<u32> id;
        for (auto& p : P) id.push_back(m.v(p, nrm(p)));
        size_t n = pts.size();
        for (size_t i = 0; i < n; i++) {
            u32 a = id[1 + i], b = id[1 + (i + 1) % n];
            if (dot(cross(P[1 + i] - P[0], P[1 + (i + 1) % n] - P[0]), Vec3(0, 0, -1)) > 0) m.tri(id[0], a, b); else m.tri(id[0], b, a);
        }
    };
    auto circle = [&](Vec2 c, f32 rx, f32 ry, int n) { std::vector<Vec2> r; for (int i = 0; i < n; i++) { f32 a = i * TAU / n; r.push_back({c.x + mcos(a) * rx, c.y + msin(a) * ry}); } return r; };
    Rgb8 eye = j.color("eye", hexrgb(0x2b1d14)), brow = j.color("brow", B.hairCol), lips = j.color("lips", shade(B.skin, 0.72f));
    f32 ey = (B.sk.eye.y - B.chinY) / hu, ex = 0.150f * j.f("eyeSpacing", 1.0f), es = j.f("eyeSize", 1.0f) * 1.15f, fierce = j.f("fierce", 0.4f);
    bool glowEyes = j.has("glow");
    if (!B.eyesHidden) for (int sx = -1; sx <= 1; sx += 2) {
        auto o = [&](std::vector<Vec2> pts) { for (auto& p : pts) p = {sx * (ex + p.x * es), ey + p.y * es}; return pts; };
        if (glowEyes) { patch(o({{-0.06f, -0.004f}, {-0.03f, 0.022f}, {0.03f, 0.026f}, {0.064f, 0.0f}, {0.03f, -0.02f}, {-0.02f, -0.022f}}), j.color("glow", hexrgb(0xff5030)), K_GLOW, 1, 0.012f, j.f("glowPower", 6)); continue; }
        if (simple) { patch(o({{-0.060f, -0.004f}, {-0.030f, 0.024f}, {0.030f, 0.026f}, {0.066f, 0.0f}, {0.030f, -0.022f}, {-0.020f, -0.024f}}), shade(eye, 0.5f), K_GLOSS, 0.3f, 0.012f); continue; }
        patch(o({{-0.062f, -0.004f}, {-0.036f, 0.022f}, {0.004f, 0.029f}, {0.042f, 0.021f}, {0.066f, -0.002f}, {0.036f, -0.022f}, {-0.020f, -0.024f}}), hexrgb(0xf3ead8), K_GLOSS, 0.3f, 0.010f);
        patch(circle({sx * (ex + 0.002f * es), ey + 0.001f * es}, 0.0245f * es, 0.0255f * es, 10), eye, K_GLOSS, 0.2f, 0.014f);
        patch(circle({sx * (ex + 0.002f * es), ey + 0.001f * es}, 0.0115f * es, 0.012f * es, 8), hexrgb(0x0c0a09), K_GLOSS, 0.15f, 0.017f);
        patch(circle({sx * (ex + 0.002f * es) - 0.009f * es, ey + 0.011f * es}, 0.0055f * es, 0.0055f * es, 6), hexrgb(0xffffff), K_GLOSS, 0.1f, 0.019f);
        // 上眼線
        patch(o({{-0.068f, -0.006f}, {-0.040f, 0.024f}, {0.004f, 0.032f}, {0.046f, 0.024f}, {0.076f, 0.002f}, {0.050f, 0.036f}, {0.004f, 0.043f}, {-0.044f, 0.034f}}), shade(brow, 0.6f), K_HAIR, 0.6f, 0.016f);
    }
    if (!B.browsHidden) for (int sx = -1; sx <= 1; sx += 2) {
        auto o = [&](std::vector<Vec2> pts) { for (auto& p : pts) p = {sx * (ex + p.x), ey + p.y}; return pts; };
        f32 f = fierce * 0.03f;
        patch(o({{-0.105f, 0.066f - f}, {-0.02f, 0.085f}, {0.085f, 0.082f + f}, {0.112f, 0.098f + f}, {0.0f, 0.118f + f * 0.5f}, {-0.108f, 0.102f - f}}), brow, K_HAIR, 0.7f, 0.022f);
    }
    if (!B.noseHidden && !simple) {
        f32 z1, z2;
        if (front(0, 0.50f, z1) && front(0, 0.335f, z2)) {
            m.col(B.skin).mat(K_SKIN, 0.6f);
            Vec3 a(0, B.chinY + 0.505f * hu, z1 + 0.012f * hu), b(0, B.chinY + 0.405f * hu, mmin(z1, z2) - 0.035f * hu), c(0, B.chinY + 0.35f * hu, z2 - 0.068f * hu), d(0, B.chinY + 0.325f * hu, z2 - 0.012f * hu);
            MeshTubeOpt to; to.seg = 7; to.div = 3;
            m.tube({a, b, c, d}, [hu](f32 t) { return hu * (0.020f + 0.026f * msin(mmin(t * 1.25f, 1.0f) * PI * 0.9f)); }, to);
        }
    }
    if (!B.mouthHidden) patch({{-0.088f, 0.210f}, {-0.03f, 0.199f}, {0.03f, 0.199f}, {0.088f, 0.210f}, {0.04f, 0.226f}, {0.0f, 0.220f}, {-0.04f, 0.226f}}, lips, K_SKIN, 0.5f, 0.008f);
    if (!B.earsHidden && !simple) for (int sx = -1; sx <= 1; sx += 2) {
        Vec3 o(sx * 0.8f * hu, B.chinY + 0.47f * hu, B.headC.z + 0.05f * hu);
        f32 t = rs.hit(o, Vec3((f32)-sx, 0, 0), 0, hu);
        if (t >= hu) continue;
        m.col(B.skin).mat(K_SKIN, 0.6f);
        m.push().move(o.x - sx * (t + 0.004f * hu), o.y, o.z).ry(sx * -0.25f).ball(0.028f * hu, 0.085f * hu, 0.052f * hu, 7, 5).pop();
        // 尖耳（精靈、哥布林）：從耳朵往上往後伸出去的一片
        std::string ears = j.str("ears", "");
        if (ears == "pointed" || ears == "long") {
            f32 L = (ears == "long" ? 0.42f : 0.24f) * hu;
            Vec3 e0(o.x - sx * (t + 0.006f * hu), o.y, o.z), e1 = e0 + Vec3(sx * 0.42f, ears == "long" ? 0.35f : 0.75f, 0.52f) * L;
            MeshTubeOpt to; to.seg = 6; to.div = 3; to.squash = 0.35f; to.up = Vec3(sx * 1.0f, 0, 0.3f);
            m.tube({e0 + Vec3(0, -0.03f * hu, 0), (e0 + e1) * 0.5f + Vec3(0, 0.02f * hu, 0), e1}, [hu](f32 q) { return hu * (0.05f * (1 - q) + 0.004f); }, to);
        }
    }
    // 角：從頭頂兩側往上、往後彎（惡魔、鬼、牛頭）。horns 是長度（頭高的倍數）
    if (j.has("horns") && j["horns"].f(0.5f) > 0) {
        f32 L = mclamp(j["horns"].isNum() ? j["horns"].f() : 0.5f, 0.1f, 2.5f) * hu, curve = mclamp(j.f("hornCurve", 0.5f), -1.0f, 1.5f), hw = mclamp(j.f("hornWidth", 1), 0.4f, 2.5f);
        Rgb8 hc = j.color("hornColor", hexrgb(0x4a4038));
        for (int sx = -1; sx <= 1; sx += 2) {
            Vec3 o(sx * 0.2f * hu, B.chinY + 1.4f * hu, B.headC.z - 0.1f * hu);
            f32 t = rs.hit(o, Vec3(0, -1, 0), 0, hu);
            if (t >= hu) continue;
            Vec3 b0 = o - Vec3(0, t + 0.03f * hu, 0), d0 = norm(Vec3(sx * 0.75f, 0.66f, 0)), d1 = norm(Vec3(sx * 0.2f, 0.8f, 0.6f * curve));
            m.col(hc).mat(K_GLOSS, 0.45f);
            MeshTubeOpt to; to.seg = simple ? 5 : 7; to.div = simple ? 3 : 6;
            m.tube({b0, b0 + d0 * (L * 0.38f), b0 + d0 * (L * 0.55f) + d1 * (L * 0.3f), b0 + d0 * (L * 0.55f) + d1 * (L * 0.62f)}, [hu, hw](f32 q) { return hu * hw * (0.062f * (1 - q) * (1 - q * 0.3f) + 0.005f); }, to);
        }
    }
    // 獠牙：從下排嘴角往上（獸人）。tusks 是長度
    if (j.has("tusks") && j["tusks"].f(0.5f) > 0 && !B.mouthHidden) {
        f32 L = mclamp(j["tusks"].isNum() ? j["tusks"].f() : 0.5f, 0.1f, 2.0f) * 0.2f * hu;
        for (int sx = -1; sx <= 1; sx += 2) {
            f32 z;
            if (!front(sx * 0.075f, 0.2f, z)) continue;
            Vec3 b0(sx * 0.075f * hu, B.chinY + 0.195f * hu, z + 0.004f * hu);
            m.col(j.color("tuskColor", hexrgb(0xe9e2cf))).mat(K_GLOSS, 0.4f);
            MeshTubeOpt to; to.seg = 5; to.div = 2;
            m.tube({b0, b0 + Vec3(sx * 0.1f, 0.55f, -0.22f) * L, b0 + Vec3(sx * 0.2f, 1.0f, -0.12f) * L}, [hu](f32 q) { return hu * (0.02f * (1 - q) + 0.003f); }, to);
        }
    }
    std::string beard = j.str("beard", "");
    if (!beard.empty() && beard != "none" && !B.mouthHidden) {
        Rgb8 bc = j.color("beardColor", brow);
        for (int sx = -1; sx <= 1; sx += 2) {
            auto o = [&](std::vector<Vec2> pts) { for (auto& p : pts) p.x *= sx; return pts; };
            patch(o({{0.0f, 0.262f}, {0.10f, 0.245f}, {0.175f, 0.165f}, {0.155f, 0.225f}, {0.06f, 0.295f}, {0.0f, 0.290f}}), bc, K_HAIR, 0.7f, 0.022f);
        }
        if (beard != "mustache") {
            f32 zc, zl, tip = beard == "full" ? -0.30f : -0.10f;
            if (front(0, 0.10f, zc) && front(0.135f, 0.09f, zl)) {
                auto g = [&](f32 x, f32 y, f32 z) { return Vec3(x * hu, B.chinY + y * hu, z); };
                Vec3 T1 = g(0.05f, 0.155f, zc - 0.03f * hu), T2 = g(-0.05f, 0.155f, zc - 0.03f * hu), L = g(0.135f, 0.09f, zl - 0.01f * hu), R = g(-0.135f, 0.09f, zl - 0.01f * hu);
                Vec3 TP = g(0, tip, zc + 0.03f * hu), BL = g(0.09f, 0.02f, zc + 0.17f * hu), BR = g(-0.09f, 0.02f, zc + 0.17f * hu);
                m.col(bc).mat(K_HAIR, 0.7f);
                Vec3 mid = (T1 + T2 + L + R + TP + BL + BR) * (1.0f / 7);
                auto tri = [&](Vec3 a, Vec3 b, Vec3 c) {
                    Vec3 n = norm(cross(b - a, c - a));
                    if (dot(n, (a + b + c) * (1.0f / 3) - mid) < 0) { std::swap(b, c); n = n * -1.0f; }
                    u32 i0 = m.v(a, n), i1 = m.v(b, n), i2 = m.v(c, n);
                    m.tri(i0, i1, i2);
                };
                tri(T1, T2, TP); tri(L, T1, TP); tri(T2, R, TP); tri(BL, L, TP); tri(R, BR, TP); tri(BR, BL, TP); tri(T1, L, BL); tri(T2, BR, R); tri(T1, BL, BR); tri(T1, BR, T2);
            }
        }
    }
}

// 肩甲：三片往下疊的弧形甲片，跟著上臂轉，肩頭一個圓蓋
void addPauldrons(Build& B, const Json& j, int sides) {
    f32 u = B.u, size = j.f("size", 1.0f) * u;
    PMat pm = pieceMat(B, j, K_STEEL, 0xb9c2cc), tm = pm, um = makeMat(K_CLOTH, shade(pm.c, 0.3f));
    if (j.has("trim")) tm.c = j.color("trim", pm.c);
    if (B.detail == 0) um.hard = 62;
    PolyMesh& X = B.X;
    u16 mp = X.mat(pm), mt = X.mat(tm), mu = X.mat(um);
    int rows = B.detail == 0 ? 2 : 3, n = B.detail == 0 ? 5 : 7;
    f32 sharp = pm.metal > 128 ? 3.0f : 1.5f;
    const Vec3* J = B.sk.rest;
    for (int side = 0; side < 2; side++) {
        if (!(sides & (1 << side))) continue;
        int ua = side ? B_UARM_R : B_UARM_L, fa = side ? B_FARM_R : B_FARM_L, cl = side ? B_CLAV_R : B_CLAV_L;
        Vec3 a = J[ua], d = norm(J[fa] - a), out = B.palm[side] * -1.0f, z(0, 0, 1);
        for (int k = 0; k < rows; k++) {
            f32 t0 = (-0.035f + k * 0.052f) * size, t1 = (0.040f + k * 0.052f) * size, r0 = (0.082f + 0.004f * k) * size, r1 = (0.104f + 0.004f * k) * size, span = 1.75f;
            auto arc = [&](f32 t, f32 r) { std::vector<Vec3> p; for (int i = 0; i < n; i++) { f32 x = -span + 2 * span * i / (n - 1); p.push_back(a + d * t + out * (mcos(x) * r - 0.012f * size) + z * (msin(x) * r * 1.05f)); } return p; };
            PSkin sk;
            sk.two(ua, cl, 0.28f - 0.06f * k);
            polyPlate(X, {arc(t0, r0), arc(mlerp(t0, t1, 0.8f), mlerp(r0, r1, 0.8f)), arc(t1, r1 + 0.003f * size)}, out, [sk](Vec3) { return sk; }, mp, mt, mu, 0.006f * size, sharp);
        }
        // 肩頭的圓蓋
        Vec3 c = a + out * (0.066f * size) - d * (0.012f * size), e1 = norm(cross(out, z)), e2 = cross(out, e1);
        std::vector<std::vector<Vec3>> rs;
        const f32 rr[3] = {0.050f, 0.038f, 0.012f}, hh[3] = {0, 0.022f, 0.036f};
        for (int q = 0; q < 3; q++) { std::vector<Vec3> ring; for (int i = 0; i < 8; i++) { f32 ang = i * TAU / 8; ring.push_back(c + out * (hh[q] * size) + (e1 * mcos(ang) + e2 * msin(ang)) * (rr[q] * size)); } rs.push_back(ring); }
        PolyMesh q;
        q.mats = X.mats;
        PSkin sk;
        sk.two(ua, cl, 0.4f);
        q.rings(rs, sk, mt, true, false, true);
        const PFace& f0 = q.f[0];
        if (dot(cross(q.v[f0.v[2]].p - q.v[f0.v[0]].p, q.v[f0.v[3]].p - q.v[f0.v[1]].p), q.v[f0.v[0]].p - c) < 0) q.flip();
        q.mats.clear();
        u32 v0 = (u32)X.v.size();
        for (auto& x : q.v) X.v.push_back(x);
        for (auto f : q.f) { for (int k = 0; k < f.n; k++) f.v[k] += v0; f.root = (u32)X.f.size(); X.f.push_back(f); }
    }
}

// 裙甲：掛在腰上的六片甲裙，每片由幾排甲片往下疊
void addTassets(Build& B, const Json& j, int sides) {
    f32 u = B.u, H = B.H;
    PMat pm = pieceMat(B, j, K_STEEL, 0xb9c2cc), tm = pm, um = makeMat(K_CLOTH, shade(pm.c, 0.3f));
    if (j.has("trim")) tm.c = j.color("trim", pm.c);
    if (B.detail == 0) um.hard = 62;
    PolyMesh& X = B.X;
    u16 mp = X.mat(pm), mt = X.mat(tm), mu = X.mat(um);
    const Vec3* J = B.sk.rest;
    f32 y0 = B.yPelvisTop - 0.01f * H, hipY = J[B_THIGH_L].y, y1 = hipY - j.f("length", 0.5f) * (hipY - J[B_SHIN_L].y) * 1.0f;
    int rows = mclamp((int)((y0 - y1) / (0.07f * H) + 0.5f), 2, B.detail == 0 ? 3 : 6), n = B.detail == 0 ? 3 : 5;
    f32 sharp = pm.metal > 128 ? 3.0f : 1.5f, zc = J[B_HIPS].z;
    const f32 panels[6][3] = {{28, 24, 1.0f}, {-28, 24, 1.0f}, {84, 27, 0.92f}, {-84, 27, 0.92f}, {146, 28, 1.0f}, {-146, 28, 1.0f}};
    f32 margin = 0.034f * u;
    Build* b = &B;
    for (auto& pn : panels) {
        if (!(sides & (pn[0] > 0 ? 2 : 1))) continue;     // 角度正的在右邊（+X）
        f32 th = pn[0] * DEG, half = pn[1] * DEG, Hh = (y0 - y1) * pn[2];
        for (int k = 0; k < rows; k++) {
            f32 ya = y0 - Hh * k / rows, yb = y0 - Hh * (k + 1.14f) / rows;
            auto arc = [&](f32 y, f32 e) {
                std::vector<Vec3> p;
                f32 f = (y0 - y) / mmax(y0 - J[B_SHIN_L].y, 0.1f);
                for (int i = 0; i < n; i++) {
                    f32 ang = th - half + 2 * half * i / (n - 1), cz = mcos(ang);
                    f32 rx = B.hipRx + margin + 0.11f * f * H * 0.5f + e, rz = (cz > 0 ? B.hipRzF : B.hipRzB) + margin + 0.12f * f * H * 0.5f + e;
                    p.push_back(Vec3(msin(ang) * rx, y, zc - cz * rz));
                }
                return p;
            };
            Vec3 outDir(msin(th), 0, -mcos(th));
            polyPlate(X, {arc(ya, 0), arc(mlerp(ya, yb, 0.8f), 0.004f * u), arc(yb, 0.009f * u)}, outDir, [b](Vec3 p) { return b->skirtSkin(p); }, mp, mt, mu, 0.005f * u, sharp);
        }
    }
}

void addCape(Build& B, const Json& j, const RayScene& body) {
    f32 H = B.H, u = B.u;
    const Vec3* J = B.sk.rest;
    PMat cm = pieceMat(B, j, K_CLOTH, 0x8c2f25), lm = cm, tm = cm;
    lm.c = j.color("lining", shade(cm.c, 0.62f));
    if (j.has("trim")) { tm.c = j.color("trim", cm.c); tm.kind = K_SILK; }
    PolyMesh& X = B.X;
    u16 mc = X.mat(cm), ml = X.mat(lm), mt = X.mat(tm);
    f32 len = j.f("length", 0.55f) * H, shW = J[B_UARM_R].x * 1.0f * j.f("width", 1.0f);
    f32 yNeck = B.yChestTop - 0.006f * H, ySh = J[B_UARM_R].y + 0.034f * H, off = 0.012f * u, far = 1.2f * H;
    int nu = B.detail == 0 ? 5 : 9, nv = B.detail == 0 ? 5 : 8;
    std::vector<std::vector<Vec3>> rows(nv, std::vector<Vec3>(nu));
    for (int i = 0; i < nu; i++) {
        f32 s = i / (f32)(nu - 1) * 2 - 1, x0 = s * shW;
        f32 y0 = mlerp(yNeck, ySh, msmooth(0.12f, 0.95f, mabs(s)));     // 上緣：繞過脖子後面，搭在兩邊肩頭上
        f32 zrun = J[B_UARM_R].z + 0.01f * H * (1 - mabs(s));
        for (int r = 0; r < nv; r++) {
            f32 v = r / (f32)(nv - 1), y = y0 - v * len * (1 - 0.05f * s * s);
            Vec3 o(x0 * 0.97f, y - 0.004f * H, J[B_CHEST].z + 0.6f * H);
            f32 t = body.hit(o, Vec3(0, 0, -1), 0, far);
            if (t < far) zrun = mmax(zrun, o.z - t + off);          // 貼著背；再往下就從最凸的地方直直垂下
            rows[r][i] = Vec3(x0 * (1 + 0.16f * v), y, zrun + 0.045f * H * v * v + 0.011f * H * v * msin(s * 8.5f));
        }
    }
    polyPlate(X, rows, Vec3(0, 0, 1), [y0 = ySh, len](Vec3 p) { PSkin s; s.two(B_CHEST, B_BACK, msmooth(0.10f, 0.55f, msat((y0 - p.y) / len))); return s; }, mc, mt, ml, 0.006f * u, 1.5f);
    // 披風貼著的地方（執行期用來算要掀多高才不會穿進身體）：左右各取下緣一點；下緣比髖關節低的話，臀部的高度再取一點
    {
        Skeleton& sk = B.sk;
        sk.capeN = 0;
        const f32 hipY = J[B_THIGH_L].y, kneeY = J[B_SHIN_L].y;
        for (int side = 0; side < 2; side++) {
            const f32 s = mclamp((side ? 1.0f : -1.0f) * J[B_THIGH_R].x / mmax(shW, 1e-4f), -1.0f, 1.0f);
            const int i = mclamp((int)((s + 1) * 0.5f * (nu - 1) + 0.5f), 0, nu - 1);
            const Vec3 hem = rows[nv - 1][i];
            int bone = B_HIPS;
            if (hem.y < hipY - 0.03f * H) {
                const bool low = hem.y < kneeY;
                bone = sk.skirtRig ? Skeleton::skirtBone(2, 1, low ? 1 : 0) : (side ? B_THIGH_R : B_THIGH_L) + (low ? 1 : 0);      // 有下襬：中間的後片（兩條腿裡比較後面的那一條）
            }
            sk.capePt[sk.capeN] = hem; sk.capeBone[sk.capeN++] = (u8)bone;
            if (hem.y < hipY - 0.08f * H) {
                int r = 0;
                for (int k = 1; k < nv; k++) if (mabs(rows[k][i].y - (hipY + 0.02f * H)) < mabs(rows[r][i].y - (hipY + 0.02f * H))) r = k;
                sk.capePt[sk.capeN] = rows[r][i]; sk.capeBone[sk.capeN++] = B_HIPS;
            }
        }
    }
    // 肩上的扣子
    B.add.bone(B_CHEST).col(j.color("clasp", hexrgb(0xc9a45a))).mat(K_GOLD, 0.35f, 1);
    for (int sx = -1; sx <= 1; sx += 2) B.add.push().move(sx * shW * 0.62f, mlerp(yNeck, ySh, 0.55f) + 0.004f * H, J[B_UARM_R].z - 0.012f * H).ball(0.016f * u, 0.012f * u, 0.016f * u, 8, 5).pop();
}

bool addPiece(Build& B, const Json& j, std::string* err) {
    std::string t = j.str("type", "");
    f32 u = B.u;
    Garment G;
    G.type = t;
    std::string side = j.str("side", "both");
    int sides = side == "L" ? 1 : side == "R" ? 2 : 3;
    auto setMat = [&](u8 kind, u32 color, f32 thick, f32 sharp = 1.5f) {
        u8 k = matKind(j, kind);
        G.mat = makeMat(k, j.color("color", hexrgb(color)));
        if (j.has("rough")) G.mat.rough = (u8)(msat(j["rough"].f()) * 255);
        if (j.has("metal")) G.mat.metal = (u8)(msat(j["metal"].f()) * 255);
        G.trim = G.mat;
        if (j.has("trim")) {
            G.trim.c = j.color("trim", G.mat.c);
            if (k == K_CLOTH || k == K_SILK) { G.trim.kind = K_SILK; G.trim.rough = 120; }
            G.trimW = j.f("trimWidth", 0.09f);
        }
        G.thick = j.f("thick", thick) * u;
        G.sharp = k == K_STEEL || k == K_GOLD || k == K_RUST ? mmax(sharp, 3.0f) : sharp;
        if (B.detail == 0) { G.mat.hard = 62; G.trim.hard = 62; }
    };
    auto band = [&](int c, f32 lo, f32 hi) { if (G.trimW > 0) G.bands.push_back({(u8)c, lo, hi}); };
    std::string sleeve = j.str("sleeve", "long");
    auto sleeves = [&]() {
        if (sleeve == "none") return;
        f32 end = sleeve == "short" ? 0.5f : 1 + j.f("sleeveLength", 0.9f);
        G.reg.arms(ALL_LO, end, sides);
        for (int s = 0; s < 2; s++) if (sides & (1 << s)) band(1 + s, end - G.trimW, end);
    };
    auto hem = [&](f32 at) { band(CH_TRUNK, at - G.trimW * 0.6f, at); };
    auto skirt = [&](f32 length, f32 width) { G.skirt = length; G.skirtWidth = width; G.pleat = j.f("pleats", 1.0f) * 0.012f * u * mmin(length * 1.6f, 1.0f); };
    Build* bp = &B;
    // 袖口往內收：胸甲、背心的肩線在肩關節內側，露出底下衣服的肩膀
    auto armhole = [&](f32 k) { f32 lim = B.sk.rest[B_UARM_R].x * k; G.reg.extra = [bp, lim](u32 v) { return (lim - mabs(bp->base.v[v].p.x)) / (0.12f * bp->H); }; };
    const f32 HIP = 4.45f;        // 下襬從骨盆最寬的地方開始垂
    if (t == "shirt" || t == "top") { setMat(K_CLOTH, 0xd8d2c4, 0.006f); f32 b = 3 + j.f("length", 1.0f); G.reg.trunk(2 + j.f("neckline", 0.0f), b); sleeves(); hem(b); }
    else if (t == "tunic") { setMat(K_CLOTH, 0x7b8463, 0.008f); G.reg.trunk(2 + j.f("neckline", 0.0f), HIP); sleeves(); skirt(j.f("length", 0.3f), j.f("width", 0.6f)); }
    else if (t == "vest") { setMat(K_LEATHER, 0x5b4030, 0.009f, 2.5f); f32 b = 3 + j.f("length", 0.8f); G.reg.trunk(2, b); hem(b); armhole(0.94f); }
    else if (t == "bodysuit") { setMat(K_CLOTH, 0x1c1f26, 0.004f); G.reg.trunk(1.7f, ALL_HI).arms(ALL_LO, 1.97f, sides).legs(ALL_LO, 1.95f, sides); }
    else if (t == "pants") {
        setMat(K_CLOTH, 0x4a4f5a, 0.007f);
        std::string len = j.str("length", "long");
        f32 end = len == "short" ? 0.42f : len == "knee" ? 1.0f : 1.9f;
        G.reg.trunk(3.8f, ALL_HI).legs(ALL_LO, end, sides);
        G.flareLeg = j.f("flare", 0) * u;
        for (int s = 0; s < 2; s++) band(3 + s, end - G.trimW, end);
    }
    else if (t == "shorts") { setMat(K_CLOTH, 0x3a3f4a, 0.006f); f32 end = j.f("length", 0.3f); G.reg.trunk(3.85f, ALL_HI).legs(ALL_LO, end, sides); for (int s = 0; s < 2; s++) band(3 + s, end - G.trimW, end); }
    else if (t == "robe") {
        setMat(K_CLOTH, 0xe8e4da, 0.009f);
        G.reg.trunk(2 + j.f("neckline", 0.0f), HIP);
        sleeves();
        if (sleeve == "long") { G.flareArm = j.f("sleeveFlare", 0.03f) * u; G.drop = j.f("sleeveDrop", 0.035f) * u; }
        skirt(j.f("length", 0.85f), j.f("width", 1.0f));
    }
    else if (t == "skirt") { setMat(K_CLOTH, 0x7a2f3a, 0.007f); G.reg.trunk(3.75f, HIP); skirt(j.f("length", 0.45f), j.f("width", 1.0f)); }
    else if (t == "boots") { setMat(K_LEATHER, 0x3a2a1e, 0.008f, 2.5f); f32 top = 2 - j.f("height", 0.5f); G.reg.legs(top, ALL_HI, sides); G.flatSole = G.bind = true; for (int s = 0; s < 2; s++) band(3 + s, top, top + G.trimW); }
    else if (t == "shoes") { setMat(K_LEATHER, 0x2a2a2e, 0.006f, 2.5f); G.reg.legs(1.93f, ALL_HI, sides); G.flatSole = G.bind = true; }
    else if (t == "gloves") { setMat(K_LEATHER, 0x3a2a1e, 0.005f, 2.0f); f32 top = 2 - j.f("length", 0.2f); G.reg.arms(top, ALL_HI, sides); G.bind = G.hands = true; for (int s = 0; s < 2; s++) band(1 + s, top, top + G.trimW); }
    else if (t == "cuirass") { setMat(K_STEEL, 0xb9c2cc, 0.014f, 4.0f); f32 b = 3 + j.f("length", 0.7f); G.reg.trunk(2, b); hem(b); armhole(0.9f); }
    else if (t == "chainmail") {
        setMat(K_CHAIN, 0x9aa3ad, 0.009f);
        G.reg.trunk(2 + j.f("neckline", 0.0f), HIP);
        if (sleeve != "none") sleeves();
        if (j.has("skirt")) skirt(j.f("skirt", 0.25f), 0.7f); else hem(HIP);
        G.pleat = 0;
    }
    else if (t == "bracers") { setMat(K_LEATHER, 0x4a3526, 0.008f, 3.0f); G.reg.arms(1.22f, 1.94f, sides); G.bind = true; for (int s = 0; s < 2; s++) { band(1 + s, 1.22f, 1.22f + G.trimW); band(1 + s, 1.94f - G.trimW, 1.94f); } }
    else if (t == "greaves") { setMat(K_STEEL, 0xb9c2cc, 0.010f, 4.0f); G.reg.legs(1.06f, 1.9f, sides); G.bind = true; for (int s = 0; s < 2; s++) { band(3 + s, 1.06f, 1.06f + G.trimW); band(3 + s, 1.9f - G.trimW, 1.9f); } }
    else if (t == "tassets") { addTassets(B, j, sides); return true; }
    else if (t == "pauldrons") { addPauldrons(B, j, sides); return true; }
    else if (t == "cape") { Json jj = j; Build* bq = &B; B.lateX.push_back([bq, jj](const RayScene& rs) { addCape(*bq, jj, rs); }); return true; }
    else if (t == "quiver") {
        Mesher& m = B.add;
        f32 H = B.H;
        const Vec3* J = B.sk.rest;
        m.bone(B_CHEST).col(j.color("color", hexrgb(0x5b4030))).mat(K_LEATHER, 0.7f);
        f32 r = 0.027f * H, L = 0.27f * H;
        m.push().move(-0.03f * H, J[B_SPINE2].y - 0.05f * H, J[B_CHEST].z + B.hipRzB + 0.012f * H + r).rz(-0.42f).rx(0.10f).cyl(r, L, 10, 0.005f);
        m.col(j.color("trim", hexrgb(0xc9a45a))).mat(K_GOLD, 0.4f, 1);
        m.push().move(0, L * 0.96f, 0).cyl(r * 1.08f, L * 0.05f, 10, 0.002f).pop();
        m.push().move(0, L * 0.02f, 0).cyl(r * 1.08f, L * 0.05f, 10, 0.002f).pop();
        for (int i = 0; i < 5; i++) {
            f32 ax = mcos(i * 1.3f) * r * 0.45f, az = msin(i * 1.3f) * r * 0.45f;
            m.col(hexrgb(0x6b5a45)).mat(K_PLAIN, 0.8f);
            m.push().move(ax, L, az).cyl(0.0035f * H, 0.07f * H, 5, 0).pop();
            m.col(hexrgb(0xe8e2d0)).mat(K_SILK, 0.8f);
            m.push().move(ax, L + 0.045f * H, az).ry(i * 0.9f).box(0.002f * H, 0.045f * H, 0.016f * H, 0).pop();
        }
        m.pop();
        return true;
    }
    else if (t == "helmet") {
        setMat(K_STEEL, 0xb9c2cc, 0.013f, 5.0f);
        f32 depth = j.f("depth", 0.46f);
        bool open = j.boolean("open", true);
        G.reg.trunk(ALL_LO, 0.999f);
        G.reg.extra = [bp, depth, open](u32 v) {
            f32 phi = bp->headAngle(bp->base.v[v].p);
            f32 line = open ? mlerp(mlerp(depth, depth + 0.16f, msmooth(0.7f, 1.3f, phi)), depth + 0.32f, msmooth(1.6f, 2.3f, phi)) : mmax(depth, 0.88f);
            return line - bp->co[0][v];
        };
        B.earsHidden = true;
        if (!open) { B.eyesHidden = B.browsHidden = B.noseHidden = B.mouthHidden = true; }
        else if (depth > 0.5f) B.browsHidden = true;
        Mesher& m = B.add;
        f32 hu = B.hu;
        if (j.has("crest")) {
            m.col(j.color("crest", hexrgb(0xb3261e))).mat(K_HAIR, 0.6f).bone(B_HEAD);
            MeshTubeOpt to; to.seg = 8; to.div = 5;
            m.tube({B.headPt(0, 1.02f, -0.10f), B.headPt(0, 1.30f, 0.02f), B.headPt(0, 1.26f, 0.30f), B.headPt(0, 0.86f, 0.52f)}, [hu](f32 tt) { return (0.05f + 0.07f * msin(tt * PI)) * hu; }, to);
        }
        if (j.boolean("horns", false)) {
            m.col(hexrgb(0xe8e0cc)).mat(K_GLOSS, 0.4f).bone(B_HEAD);
            MeshTubeOpt to; to.seg = 7; to.div = 4;
            for (int sx = -1; sx <= 1; sx += 2) m.tube({B.headPt(sx * 0.27f, 0.80f, 0.0f), B.headPt(sx * 0.50f, 0.92f, 0.0f), B.headPt(sx * 0.62f, 1.22f, -0.04f)}, [hu](f32 tt) { return 0.06f * hu * (1 - tt * 0.9f); }, to);
        }
        if (!open) {      // 眼縫
            const Json jj = j;
            B.late.push_back([bp, hu](const RayScene& rs) {
                Mesher& mm = bp->add;
                mm.bone(B_HEAD).col(hexrgb(0x08080a)).mat(K_PLAIN, 0.9f);
                f32 ey = (bp->sk.eye.y - bp->chinY) / hu;
                for (int sx = -1; sx <= 1; sx += 2) {
                    Vec3 o(sx * 0.15f * hu, bp->chinY + ey * hu, bp->headC.z - 0.8f * hu);
                    f32 tt = rs.hit(o, Vec3(0, 0, 1), 0, hu);
                    if (tt < hu) mm.push().move(o.x, o.y, o.z + tt - 0.002f).box(0.13f * hu, 0.03f * hu, 0.01f * hu, 0.002f).pop();
                }
            });
        }
    }
    else if (t == "hood") {
        setMat(K_CLOTH, 0x2a2d34, 0.014f, 1.0f);
        bool mask = j.boolean("mask", false);
        G.reg.trunk(ALL_LO, 2.1f);
        f32 eyeY = B.sk.eye.y, hu = B.hu;
        G.reg.extra = [bp, mask, eyeY, hu](u32 v) {
            if (bp->base.v[v].s.j[0] != B_HEAD) return 1.0f;
            Vec3 p = bp->base.v[v].p;
            f32 frontness = msmooth(0.02f * hu, -0.10f * hu, p.z - bp->headC.z);
            f32 open;
            if (mask) open = mmax(mabs(p.y - (eyeY + 0.01f * hu)) / (0.085f * hu), mabs(p.x) / (0.31f * hu)) - 1;
            else { f32 ex = p.x / (0.30f * hu), ey = (p.y - (eyeY - 0.07f * hu)) / (0.40f * hu); open = (ex * ex + ey * ey - 1) * 0.6f; }
            return mlerp(1.0f, open, frontness);
        };
        B.earsHidden = true;
        if (mask) { B.mouthHidden = B.noseHidden = B.browsHidden = true; }
    }
    else if (t == "mask") {
        setMat(K_CLOTH, 0x2a2d34, 0.006f, 1.5f);
        G.reg.trunk(ALL_LO, 0.999f);
        G.reg.extra = [bp](u32 v) { f32 phi = bp->headAngle(bp->base.v[v].p); return mmin(bp->co[0][v] - 0.585f, (1.75f - phi) * 0.5f); };
        B.mouthHidden = B.noseHidden = true;
    }
    else if (t == "belt") {
        setMat(K_LEATHER, 0x3a2a1e, 0.011f, 3.0f);
        G.reg.trunk(3.84f, 4.1f);
        G.bind = true;
        Rgb8 bc = j.color("buckle", hexrgb(0xc9a45a));
        B.late.push_back([bp, bc](const RayScene& rs) {      // 帶扣
            f32 y = bp->yChestBot + (bp->yPelvisTop - bp->yChestBot) * 0.97f, zc = bp->sk.rest[B_HIPS].z;
            Vec3 o(0, y, zc - 0.5f);
            f32 tt = rs.hit(o, Vec3(0, 0, 1), 0, 0.5f);
            if (tt >= 0.5f) return;
            Mesher& mm = bp->add;
            mm.bone(B_HIPS).col(bc).mat(K_GOLD, 0.35f, 1);
            mm.push().move(0, y, o.z + tt - 0.004f * bp->u).box(0.052f * bp->u, 0.044f * bp->u, 0.012f * bp->u, 0.004f * bp->u).pop();
        });
    }
    else if (t == "sash") { setMat(K_SILK, 0x8c2f25, 0.010f); G.reg.trunk(3.5f, 4.12f); G.bind = true; }
    else if (t == "collar") { setMat(K_CLOTH, 0xe8e4da, 0.007f, 2.0f); G.reg.trunk(1.38f, 2.07f); G.flareTop = j.f("flare", 0.016f) * u; }
    else if (t == "scarf") { setMat(K_CLOTH, 0xb3261e, 0.018f, 0.5f); G.reg.trunk(1.0f, 2.12f); }
    else if (t == "headband") {
        setMat(K_CLOTH, 0xb3261e, 0.006f, 2.0f);
        G.reg.trunk(0.27f, 0.38f);
        if (j.boolean("tails", G.mat.kind == K_CLOTH || G.mat.kind == K_SILK)) {     // 後腦勺打結垂下來的兩條帶子
            PMat tm2 = G.mat;
            tm2.twoSided = true;
            u16 mi = B.X.mat(tm2);
            PSkin head;
            head.one(B_HEAD);
            f32 hu = B.hu;
            for (int sx = -1; sx <= 1; sx += 2)
                polyTube(B.X, {B.headPt(sx * 0.02f, 0.68f, 0.40f), B.headPt(sx * 0.07f, 0.52f, 0.50f), B.headPt(sx * 0.11f, 0.22f, 0.50f), B.headPt(sx * 0.13f, -0.02f, 0.46f)}, 3, [hu](f32 tt) { return hu * (0.035f + 0.02f * tt); }, 0.15f, Vec3(1, 0, 0), 4, [head](f32) { return head; }, mi);
        }
    }
    else if (t == "wraps") {
        setMat(K_CLOTH, 0xd8d2c4, 0.005f);
        G.bind = true;
        if (j.str("on", "arms") == "legs") G.reg.legs(1.1f, 1.95f, sides); else { G.reg.arms(1.15f, ALL_HI, sides); G.hands = true; }
    }
    else if (t == "layer") {
        setMat(K_CLOTH, 0x888888, 0.008f);
        const Json& c = j["cover"];
        f32 lo[CH_N], hi[CH_N];
        for (int k = 0; k < CH_N; k++) { lo[k] = 1e9f; hi[k] = -1e9f; }
        auto put = [&](int ch, f32 a, f32 b) { if (b > a) { lo[ch] = mmin(lo[ch], a); hi[ch] = mmax(hi[ch], b); } };
        for (size_t i = 0; i < c.k.size(); i++) {
            f32 a = c.a[i][0].f(0), b = c.a[i][1].f(1);
            f32 a2 = a <= 0 ? ALL_LO : a, b2 = b >= 1 ? ALL_HI : b;
            const std::string& p = c.k[i];
            if (p == "head") put(0, a, b);
            else if (p == "neck") put(0, 2 - b, 2 - a);
            else if (p == "chest") put(0, 2 + a, 3 + (b - 1));
            else if (p == "waist") put(0, 3 + a, 3 + b);
            else if (p == "pelvis") put(0, 4 + a, b >= 1 ? ALL_HI : 4 + b);
            else if (p == "shoulder") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(1 + s, ALL_LO, 0.3f); }
            else if (p == "upperArm") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(1 + s, a <= 0 ? ALL_LO : a, b); }
            else if (p == "foreArm") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(1 + s, 1 + a, 1 + b); }
            else if (p == "hand") { for (int s = 0; s < 2; s++) if (sides & (1 << s)) put(1 + s, 2 + a, b2 > 3 ? ALL_HI : 2 + b); G.hands = true; }
            else if (p == "thigh") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(3 + s, a2, b); }
            else if (p == "shin") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(3 + s, 1 + a, 1 + b); }
            else if (p == "foot") for (int s = 0; s < 2; s++) { if (sides & (1 << s)) put(3 + s, 2 + a, ALL_HI); }
            else { if (err) *err = "layer 的 cover 沒有「" + p + "」這個部位。可用的：head neck chest waist pelvis shoulder upperArm foreArm hand thigh shin foot"; return false; }
        }
        for (int k = 0; k < CH_N; k++) if (hi[k] > lo[k]) { G.reg.lo[k] = lo[k]; G.reg.hi[k] = hi[k]; }
        G.flareArm = G.flareLeg = j.f("flare", 0) * u;
    }
    else {
        if (err) *err = "沒有「" + t + "」這種服裝。可用的：" + std::string(outfitTypes());
        return false;
    }
    B.gs.push_back(std::move(G));
    return true;
}

void Build::assemble() {
    // 控制網格切好之後：法線、每條邊兩側的面、手掌的面
    size_t nv = base.v.size(), nf = base.f.size();
    base.vertexNormals(bn);
    acc.assign(nv, 0);
    topInner.assign(nv, -1);
    handFace.assign(nf, 0);
    vertFaces.assign(nv, {});
    for (size_t f = 0; f < nf; f++) {
        const PFace& q = base.f[f];
        for (int k = 0; k < q.n; k++) {
            u32 a = q.v[k], b = q.v[(k + 1) % q.n];
            auto it = edgeFaces.find(ek(a, b));
            if (it == edgeFaces.end()) edgeFaces.emplace(ek(a, b), std::make_pair((i32)f, -1)); else it->second.second = (i32)f;
            int c = chain[a];
            if ((c == CH_ARM_L || c == CH_ARM_R) && co[c][a] > 2.005f) handFace[f] = 1;
            vertFaces[a].push_back((u32)f);
        }
    }
    // 皮膚
    P.mats = base.mats;
    P.v = base.v;
    P.f = base.f;
    for (size_t f = 0; f < nf; f++) P.f[f].root = (u32)f;
    skinF1 = (u32)nf;
    for (size_t gi = 0; gi < gs.size(); gi++) shell((int)gi);
    // 被外面的衣服整個包住的面刪掉（皮膚和裡面那幾層都是）
    std::vector<i32> hide(nf);
    for (size_t f = 0; f < nf; f++) {
        const PFace& q = base.f[f];
        i32 h = 1 << 30;
        for (int k = 0; k < q.n; k++) h = mmin(h, topInner[q.v[k]]);
        hide[f] = h;
        if (h >= 0 || handFace[f] || bare) P.f[f].hidden = true;
    }
    for (size_t gi = 0; gi < gs.size(); gi++) {
        const Garment& g = gs[gi];
        for (u32 k = g.f0; k < g.f1; k++) if (hide[P.f[k].root] > (i32)gi) P.f[k].hidden = true;
    }
    for (auto& r : rims) if (mmin(topInner[r.a], topInner[r.b]) > r.g) P.f[r.pf].hidden = true;
    for (int sd = 0; sd < 2; sd++) if (!bare || bareFist || handMat[sd] >= 0) fist(sd);
    P.append(X);
    if (!lateX.empty()) {
        X = PolyMesh();
        RayScene rs;
        rs.build(P);
        for (auto& fn : lateX) fn(rs);
        P.append(X);
    }
}
}  // namespace

const char* outfitTypes() { return "shirt,top,tunic,vest,bodysuit,pants,shorts,robe,skirt,boots,shoes,gloves,cuirass,chainmail,pauldrons,bracers,greaves,tassets,belt,sash,helmet,hood,mask,headband,scarf,collar,wraps,cape,quiver,layer"; }
const char* hairStyles() { return "short,topknot,bun,ponytail,long,braid,spiky,bob,bald"; }

BodyShape parseBody(const Json& j) {
    BodyShape s;
    s.height = mclamp(j.f("height", s.height), 0.5f, 4.0f);
    s.build = msat(j.f("build", s.build));
    s.shoulders = mclamp(j.f("shoulders", 1), 0.7f, 1.5f);
    s.hips = mclamp(j.f("hips", 1), 0.7f, 1.4f);
    s.legs = mclamp(j.f("legs", 1), 0.7f, 1.3f);
    s.arms = mclamp(j.f("arms", 1), 0.7f, 1.4f);
    s.head = mclamp(j.f("head", 1), 0.7f, 2.0f);
    s.female = msat(j.f("female", 0));
    s.belly = msat(j.f("belly", 0));
    s.child = msat(j.f("child", 0));
    s.elder = msat(j.f("elder", 0));
    s.limbs = mclamp(j.f("limbs", 1), 0.5f, 2.0f);
    s.hands = mclamp(j.f("hands", 1), 0.6f, 2.0f);
    return s;
}

bool buildCharacter(const Json& spec, Character& out, std::string* err) {
    Build B;
    B.sh = parseBody(spec["body"]);
    B.sk.build(B.sh);
    B.H = B.sh.height; B.u = B.sk.scale; B.hs = B.sh.head;
    B.detail = mclamp(spec.i("detail", 1), 0, 3);
    B.skin = spec.color("skin", hexrgb(0xd8b496));
    B.skinMat = makeMat(K_SKIN, B.skin);
    B.skinMat.rough = 150;
    B.jaw = msat(spec["face"].f("jaw", mlerp(0.5f, 0.22f, B.sh.female)));
    // 人形：form 可以只寫種類（"skeleton"），也可以寫成物件（{"type": "automaton", "style": "block", …}）
    Json form = spec["form"];
    if (form.isStr()) { Json o = Json::obj(); o.set("type", form); form = o; }
    std::string formType = form.isObj() ? form.str("type", "human") : "human";
    if (formType != "human" && formType != "automaton" && formType != "skeleton") {
        if (err) *err = "人物的 form「" + formType + "」不認得。可以用的：" + formNames();
        return false;
    }
    B.bare = formType != "human";
    B.makeBase();
    BodyMeasure bm;
    if (B.bare) {
        B.measure(bm);
        B.bareFist = formUsesFist(form);
        B.fistMat = formFistMat(form);
        if (B.detail == 0) B.fistMat.hard = 62;
    }
    const Json& outfit = spec["outfit"];
    // 有會垂下來的下襬（長袍、裙子、衣襬、裙甲）就先配好下襬骨頭，後面每一件都用同一組
    for (size_t i = 0; i < outfit.size(); i++) {
        const std::string t = outfit[i].str("type", "");
        if (t == "robe" || t == "skirt" || t == "tunic" || t == "tassets" || outfit[i].has("skirt")) { B.sk.addSkirtRig(); break; }
    }
    for (size_t i = 0; i < outfit.size(); i++) if (!addPiece(B, outfit[i], err)) return false;
    // 沒有指定下身或上身的衣服時，自動補上貼身的基本布料（放在最裡面）
    bool hasPelvis = false, hasChest = false;
    for (auto& g : B.gs) {
        if (g.reg.has(0) && g.reg.lo[0] <= 4.3f && (g.reg.hi[0] >= 4.9f || g.skirt > 0)) hasPelvis = true;
        if (g.reg.has(0) && g.reg.lo[0] <= 2.4f && g.reg.hi[0] >= 2.9f) hasChest = true;
    }
    if (!hasChest && !B.bare && spec.boolean("underwear", true)) {
        Garment G; G.type = "base"; G.mat = makeMat(K_CLOTH, hexrgb(0x3a3f4a)); G.trim = G.mat; G.thick = 0.004f * B.u;
        if (B.detail == 0) G.mat.hard = G.trim.hard = 62;
        G.reg.trunk(2.25f, 3.0f);
        B.gs.insert(B.gs.begin(), std::move(G));
    }
    if (!hasPelvis && !B.bare && spec.boolean("underwear", true)) {
        Garment G; G.type = "base"; G.mat = makeMat(K_CLOTH, hexrgb(0x3a3f4a)); G.trim = G.mat; G.thick = 0.004f * B.u;
        if (B.detail == 0) G.mat.hard = G.trim.hard = 62;
        G.reg.trunk(4.0f, ALL_HI).legs(ALL_LO, 0.42f);
        B.gs.insert(B.gs.begin(), std::move(G));
    }
    Json noHair = Json::obj();
    if (B.bare) noHair.set("style", Json("none"));      // 人形預設沒有頭髮（要的話照樣寫 hair）
    addHair(B, spec.has("hair") ? spec["hair"] : noHair);
    for (auto& g : B.gs) B.cutsFor(g);
    B.assemble();
    int L = B.detail;
    PolyMesh P0 = B.P;
    if (L == 0) {
        bakeAo(P0, 32, 0.3f * B.u, 0.6f);
        P0.toMesh(out.mesh);
        out.lod = out.mesh; out.far = out.mesh;
    } else {
        PolyMesh P1 = P0;
        P1.subdivide(1);
        bakeAo(P1, L >= 3 ? 160 : 48, 0.3f * B.u, 0.9f);
        PolyMesh PL = P1;
        if (L > 1) PL.subdivide(L - 1);
        // 頭髮：從頭頂往下的髮流，一束一束
        {
            std::vector<Vec3> nl;
            bool any = false;
            for (auto& x : PL.v) if (x.b < 0) { any = true; break; }
            if (any) {
                PL.vertexNormals(nl);
                f32 stripes = 3.0f * (1 << L);
                for (size_t i = 0; i < PL.v.size(); i++) {
                    PVert& x = PL.v[i];
                    if (x.b >= 0) continue;
                    f32 th = matan2(x.p.x, x.p.z - B.headC.z), yy = (x.p.y - B.chinY) / B.hu;
                    f32 w = 0.5f + 0.5f * msin(th * stripes + msin(yy * 9 + th * 2) * 0.9f);
                    x.p = x.p + nl[i] * (-x.b * (w * w - 0.35f) * msat((1.02f - yy) * 6));
                    x.b = 0;
                }
            }
        }
        // 下襬的褶子：越往下越深
        f32 zc = B.sk.rest[B_HIPS].z;
        for (auto& x : PL.v) {
            if (x.b <= 0) continue;
            Vec3 r(x.p.x, 0, x.p.z - zc);
            f32 th = matan2(r.x, r.z);
            x.p = x.p + norm(r) * (x.b * x.a * msqrt(x.a) * msin(th * 11 + msin(th * 3) * 0.8f));
        }
        // 低面數的版本用同一批頂點在最細那一級的位置，換的時候輪廓才不會跳
        for (size_t i = 0; i < P1.v.size(); i++) P1.v[i].p = PL.v[i].p;
        for (size_t i = 0; i < P0.v.size(); i++) { P0.v[i].p = PL.v[i].p; P0.v[i].ao = P1.v[i].ao; }
        PL.toMesh(out.mesh);
        if (L > 1) P1.toMesh(out.lod); else out.lod = out.mesh;
        P0.toMesh(out.far);
    }
    // 人形的零件：三個距離各做一份（細的那份給近的，越遠斷面的邊數越少、小零件省掉）
    if (B.bare) {
        Mesh f0, f1, f2;
        if (L == 0) {
            if (!buildForm(form, bm, 1, f0, err) || !buildForm(form, bm, 2, f2, err)) return false;
            f1 = f0;
        } else if (!buildForm(form, bm, 0, f0, err) || !buildForm(form, bm, 1, f1, err) || !buildForm(form, bm, 2, f2, err)) return false;
        out.mesh.append(f0); out.lod.append(f1); out.far.append(f2);
    }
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
    // 五官和其他要貼在表面上的小東西
    {
        RayScene rs;
        rs.build(out.mesh);
        if (!B.bare && spec.boolean("features", true)) addFace(B, spec["face"], rs, B.detail == 0);
        for (auto& fn : B.late) fn(rs);
    }
    out.mesh.append(B.add.out);
    out.lod.append(B.add.out);
    out.mesh.append(weapons);
    out.lod.append(weapons);
    out.far.append(weapons);
    out.name = spec.str("name", "character");
    out.shape = B.sh;
    out.sk = B.sk;
    out.radius = 0.2f * B.H * mlerp(0.9f, 1.2f, B.sh.build);
    return true;
}

}  // namespace mo
