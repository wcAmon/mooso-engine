#include "kimodo.h"

#include <algorithm>

namespace mo {

// SOMA 的 30 關節控制骨架（kimodo.cpp 的 src/skeleton.hpp，出自 NVIDIA Kimodo 的定義）
const char* const SOMA_NAME[SOMA_J] = {
    "Hips", "Spine1", "Spine2", "Chest", "Neck1", "Neck2", "Head", "Jaw", "LeftEye", "RightEye",
    "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "LeftHandThumbEnd", "LeftHandMiddleEnd",
    "RightShoulder", "RightArm", "RightForeArm", "RightHand", "RightHandThumbEnd", "RightHandMiddleEnd",
    "LeftLeg", "LeftShin", "LeftFoot", "LeftToeBase", "RightLeg", "RightShin", "RightFoot", "RightToeBase"};
const i8 SOMA_PARENT[SOMA_J] = {-1, 0, 1, 2, 3, 4, 5, 6, 6, 6, 3, 10, 11, 12, 13, 13, 3, 16, 17, 18, 19, 19, 0, 22, 23, 24, 0, 26, 27, 28};
const f32 SOMA_OFFSET[SOMA_J][3] = {
    {0.0f, 0.988f, 0.0f}, {-0.00013727f, 0.0500376256f, -0.00053726669f}, {-1.86574103e-09f, 0.0712530139f, -0.000298248546f},
    {-5.75188398e-09f, 0.0755006305f, -0.00815970992f}, {-0.00181676517f, 0.263112953f, -0.00553348292f},
    {-2.85102231e-08f, 0.0770939664f, 0.0230258546f}, {-4.5975437e-08f, 0.0612891595f, 0.0195370861f},
    {2.63687901e-05f, 0.0047559225f, 0.0309494062f}, {0.0320638079f, 0.0538020513f, 0.0758688308f},
    {-0.0322244017f, 0.05361869f, 0.0755823359f}, {0.0162165175f, 0.232371641f, 0.0511341324f},
    {0.149198457f, 2.19397873e-08f, -0.0550232576f}, {0.287393078f, 2.50268389e-09f, -2.58787737e-05f},
    {0.270939812f, -7.06625108e-09f, 2.60897248e-05f}, {0.122686267f, -0.0322017573f, 0.0483306876f},
    {0.190119595f, -0.00312878387f, -0.000339570373f}, {-0.0138011824f, 0.231803086f, 0.0521415786f},
    {-0.150371962f, 1.17387901e-07f, -0.0554560437f}, {-0.287366393f, 1.87628082e-08f, -2.59709359e-05f},
    {-0.271336198f, -1.16767401e-09f, 2.61269368e-05f}, {-0.122642483f, -0.0321145448f, 0.0480403904f},
    {-0.190005945f, -0.00306615542f, -0.0003157343f}, {0.10043214f, -0.0843452671f, 0.0259565473f},
    {-1e-08f, -0.432217537f, -0.00802912805f}, {1e-08f, -0.421550959f, -0.0348152298f},
    {0.0f, -0.0505947206f, 0.132315294f}, {-0.10047278f, -0.0829525995f, 0.0262031695f},
    {1e-08f, -0.433622059f, -0.00805555828f}, {2e-08f, -0.421173943f, -0.0347839785f},
    {-3.42907669e-09f, -0.0507960932f, 0.132841956f}};

namespace {

enum {
    S_HIPS = 0, S_SPINE1, S_SPINE2, S_CHEST, S_NECK1, S_NECK2, S_HEAD, S_JAW, S_EYE_L, S_EYE_R,
    S_CLAV_L, S_UARM_L, S_FARM_L, S_HAND_L, S_THUMB_L, S_MID_L,
    S_CLAV_R, S_UARM_R, S_FARM_R, S_HAND_R, S_THUMB_R, S_MID_R,
    S_THIGH_L, S_SHIN_L, S_FOOT_L, S_TOE_L, S_THIGH_R, S_SHIN_R, S_FOOT_R, S_TOE_R
};
// 動作表示的欄位位置（kimodo.cpp 的 motion_rep）
enum { F_POS = 5, F_ROT = 95, F_VEL = 275, F_CON = 365 };
// SOMA 關節 → 引擎骨頭（-1：引擎沒有，從旁邊的骨頭推）
const i8 TO_BONE[SOMA_J] = {B_HIPS, B_SPINE, B_SPINE2, B_CHEST, B_NECK, -1, B_HEAD, -1, -1, -1,
                            B_CLAV_L, B_UARM_L, B_FARM_L, B_HAND_L, -1, -1, B_CLAV_R, B_UARM_R, B_FARM_R, B_HAND_R, -1, -1,
                            B_THIGH_L, B_SHIN_L, B_FOOT_L, B_TOE_L, B_THIGH_R, B_SHIN_R, B_FOOT_R, B_TOE_R};

inline int armSide(int j) { return j >= S_UARM_L && j <= S_MID_L ? 0 : j >= S_UARM_R && j <= S_MID_R ? 1 : -1; }
// 兩邊的座標差一個繞 Y 軸的半圈：引擎面向 -Z、右手在 +X；SOMA 面向 +Z、左手在 +X
inline Vec3 flip(Vec3 v) { return Vec3(-v.x, v.y, -v.z); }
inline Quat flip(Quat q) { return Quat(-q.x, q.y, -q.z, q.w); }
inline Vec3 soff(int j) { return Vec3(SOMA_OFFSET[j][0], SOMA_OFFSET[j][1], SOMA_OFFSET[j][2]); }
inline Quat yawQ(f32 yaw) { return qy(-yaw); }                        // 模型空間 → 世界：角色往右轉 yaw
inline Vec3 rootPos(const ForgeRoot& r) { return Vec3(r.side, r.up, -r.fwd); }
inline f32 sq(f32 x) { return x * x; }

// 朝向（弧度）：由兩個髖關節連線算，0＝面向 +Z（和 Kimodo 訓練資料的算法相同）
f32 somaHeading(const SomaPose& sp) {
    Vec3 a = sp.p[S_THIGH_L] - sp.p[S_THIGH_R];
    return matan2(-a.z, a.x);
}

void finishExtras(const Skeleton& sk, Pose& p) {
    p.rot[B_PROP_R] = p.rot[B_HAND_R]; p.rot[B_PROP_L] = p.rot[B_HAND_L];
    p.rot[B_BACK] = p.rot[B_CHEST];
    for (int b = B_AUX0; b < B_COUNT; b++) p.rot[b] = sk.parent[b] >= 0 ? p.rot[sk.parent[b]] : p.rot[B_CHEST];
    poseTwist(sk, p);
}

// 沿時間磨順。wrap：循環的資料（最後一格等於第一格），兩頭要接起來算，磨完才不會在接縫留下落差
void gauss(std::vector<Vec3>& x, f32 sigma, bool wrap = false) {
    int n = (int)x.size();
    if (sigma <= 0 || n < 2) return;
    int r = (int)mceil(sigma * 3);
    std::vector<f32> k(2 * r + 1);
    f32 sum = 0;
    for (int i = 0; i <= 2 * r; i++) { k[i] = mexp(-0.5f * sq((i - r) / sigma)); sum += k[i]; }
    std::vector<Vec3> y(n);
    const int m = n - 1;
    wrap = wrap && m >= 2;
    for (int i = 0; i < n; i++) {
        Vec3 a(0);
        for (int d = -r; d <= r; d++) a = a + x[wrap ? ((i + d) % m + m) % m : mclamp(i + d, 0, n - 1)] * (k[d + r] / sum);
        y[i] = a;
    }
    if (wrap) y[m] = y[0];
    x.swap(y);
}
void gauss1(std::vector<f32>& x, f32 sigma, bool wrap = false) {
    std::vector<Vec3> v(x.size());
    for (size_t i = 0; i < x.size(); i++) v[i] = Vec3(x[i], 0, 0);
    gauss(v, sigma, wrap);
    for (size_t i = 0; i < x.size(); i++) x[i] = v[i].x;
}

void worldToModel(const Pose& w, const ForgeRoot& r, Pose& m) {
    Quat inv = conj(yawQ(r.yaw));
    m.hips = rot(inv, w.hips - rootPos(r));
    for (int b = 0; b < B_COUNT; b++) m.rot[b] = norm(inv * w.rot[b]);
}

ForgeRoot rootAtTime(const ForgeJob& J, f32 t) {
    const Clip& c = *J.clip;
    const f32 H = J.sk->height;
    if (J.track.size() < 2) {
        f32 r[4];
        c.rootAt(t, r);
        return {r[0] * H, r[1] * H, r[2] * H, r[3] * DEG};
    }
    int n = (int)J.track.size();
    f32 laps = 0;
    if (c.loop && c.duration > 0) { laps = mfloor(t / c.duration); t -= laps * c.duration; }
    f32 f = mclamp(t * J.trackRate, 0.0f, (f32)(n - 1));
    int i = mmin((int)f, n - 2);
    f32 u = f - i;
    const ForgeRoot& a = J.track[i]; const ForgeRoot& b = J.track[i + 1]; const ForgeRoot& z0 = J.track[0]; const ForgeRoot& z1 = J.track[n - 1];
    ForgeRoot o;
    o.fwd = a.fwd + (b.fwd - a.fwd) * u + laps * (z1.fwd - z0.fwd);
    o.side = a.side + (b.side - a.side) * u + laps * (z1.side - z0.side);
    o.up = a.up + (b.up - a.up) * u;
    o.yaw = a.yaw + (b.yaw - a.yaw) * u + laps * (z1.yaw - z0.yaw);
    return o;
}

// 寫一格的約束
struct ConRow {
    f32* o;
    f32* m;
    void root(const SomaPose& sp, bool y, bool head) {
        o[0] = sp.p[0].x; o[2] = sp.p[0].z; m[0] = m[2] = 1;
        if (y) { o[1] = sp.p[0].y; m[1] = 1; }
        if (head) { f32 h = somaHeading(sp); o[3] = mcos(h); o[4] = msin(h); m[3] = m[4] = 1; }
    }
    void pos(int j, Vec3 p) {         // 水平位置是相對這一格骨盆（平滑後的根）的
        f32* a = o + F_POS + 3 * j; f32* b = m + F_POS + 3 * j;
        a[0] = p.x - o[0]; a[1] = p.y; a[2] = p.z - o[2];
        b[0] = b[1] = b[2] = 1;
    }
    void rot6(int j, Quat q) {        // 旋轉矩陣的前兩欄
        Vec3 X = rot(q, Vec3(1, 0, 0)), Y = rot(q, Vec3(0, 1, 0));
        f32* a = o + F_ROT + 6 * j; f32* b = m + F_ROT + 6 * j;
        a[0] = X.x; a[1] = X.y; a[2] = X.z; a[3] = Y.x; a[4] = Y.y; a[5] = Y.z;
        for (int k = 0; k < 6; k++) b[k] = 1;
    }
    void hand(const SomaPose& sp, int side) {     // 手腕位置、中指末端位置、手掌旋轉（和模型訓練時的格式相同）
        int h = side ? S_HAND_R : S_HAND_L, mid = side ? S_MID_R : S_MID_L;
        pos(h, sp.p[h]); pos(mid, sp.p[mid]); rot6(h, sp.q[h]);
    }
    void body(const SomaPose& sp) {               // 整個人的姿勢：30 個關節的位置＋雙腳雙手的旋轉
        root(sp, true, true);
        for (int j = 0; j < SOMA_J; j++) pos(j, sp.p[j]);
        rot6(S_FOOT_L, sp.q[S_FOOT_L]); rot6(S_FOOT_R, sp.q[S_FOOT_R]); rot6(S_HAND_L, sp.q[S_HAND_L]); rot6(S_HAND_R, sp.q[S_HAND_R]);
    }
};

}  // namespace

void SomaMap::init(const Skeleton& sk) {
    const Vec3* R = sk.rest;
    f32 legE = len(R[B_SHIN_L] - R[B_THIGH_L]) + len(R[B_FOOT_L] - R[B_SHIN_L]);
    f32 legS = len(soff(S_SHIN_L)) + len(soff(S_FOOT_L));
    k = legE / legS;
    for (int s = 0; s < 2; s++) {
        Vec3 d = norm(R[s ? B_HAND_R : B_HAND_L] - R[s ? B_FARM_R : B_FARM_L]);
        armQ[s] = qbetween(d, Vec3(s ? 1.0f : -1.0f, 0, 0));
    }
    midE = (R[B_THIGH_L] + R[B_THIGH_R]) * 0.5f - R[B_HIPS];
    midRestE = R[B_HIPS] + midE;
    midS = (soff(S_THIGH_L) + soff(S_THIGH_R)) * 0.5f;
    midRestS = soff(S_HIPS) + midS;
}

void somaFromPose(const SomaMap& m, const Skeleton& sk, const Pose& pose, const ForgeRoot& root, SomaPose& out) {
    (void)sk;
    Quat yq = yawQ(root.yaw);
    for (int j = 0; j < SOMA_J; j++) {
        int b = TO_BONE[j], s = armSide(j);
        Quat qe = b >= 0 ? pose.rot[b] : j == S_NECK2 ? nlerp(pose.rot[B_NECK], pose.rot[B_HEAD], 0.5f) : j <= S_EYE_R ? pose.rot[B_HEAD] : pose.rot[s ? B_HAND_R : B_HAND_L];
        qe = yq * qe;
        if (s >= 0) qe = qe * conj(m.armQ[s]);
        out.q[j] = norm(flip(qe));
    }
    // 骨盆：讓兩個髖關節的中點對得上（位移照腿長的比例縮放）
    Vec3 midW = rootPos(root) + rot(yq, pose.hips + rot(pose.rot[B_HIPS], m.midE));
    Vec3 midS = m.midRestS + flip(midW - m.midRestE) * (1.0f / m.k);
    out.p[0] = midS - rot(out.q[0], m.midS);
    for (int j = 1; j < SOMA_J; j++) out.p[j] = out.p[SOMA_PARENT[j]] + rot(out.q[SOMA_PARENT[j]], soff(j));
}

void somaFk(const f32* root, const f32* local, SomaPose& out) {
    for (int j = 0; j < SOMA_J; j++) {
        Quat l = norm(Quat(local[j * 4], local[j * 4 + 1], local[j * 4 + 2], local[j * 4 + 3]));
        int p = SOMA_PARENT[j];
        if (p < 0) { out.q[j] = l; out.p[j] = Vec3(root[0], root[1], root[2]); }
        else { out.q[j] = norm(out.q[p] * l); out.p[j] = out.p[p] + rot(out.q[p], soff(j)); }
    }
}

void somaToWorld(const SomaMap& m, const Skeleton& sk, const SomaPose& sp, Pose& w) {
    for (int b = 0; b < B_COUNT; b++) w.rot[b] = Quat();
    for (int j = 0; j < SOMA_J; j++) {
        int b = TO_BONE[j], s = armSide(j);
        if (b < 0) continue;
        Quat qe = flip(sp.q[j]);
        if (s >= 0) qe = qe * m.armQ[s];
        w.rot[b] = norm(qe);
    }
    Vec3 midS = sp.p[0] + rot(sp.q[0], m.midS);
    Vec3 midW = m.midRestE + flip(midS - m.midRestS) * m.k;
    w.hips = midW - rot(w.rot[B_HIPS], m.midE);
    finishExtras(sk, w);
}

void ForgeOpts::read(const Json& j) {
    if (!j.isObj()) return;
    prompt = j.str("prompt", prompt);
    seeds = j.i("seeds", seeds); steps = j.i("steps", steps);
    textCfg = j.f("text", textCfg); conCfg = j.f("constraint", conCfg); pull = j.f("pull", pull); release = j.i("release", release);
    rootPull = j.f("rootPull", rootPull); loop = j.str("loop", loop);
    stretch = j.f("stretch", stretch); keyEvery = j.i("keyEvery", keyEvery); pre = j.i("pre", pre); post = j.i("post", post); cycles = j.i("cycles", cycles);
    arms = j.str("arms", arms); feet = j.boolean("feet", feet); look = j.boolean("look", look);
    maxSpeed = j.f("maxSpeed", maxSpeed);
    lookPull = j.f("lookPull", lookPull);
    if (j["pitch"].isArr() && j["pitch"].size() == 2) { pitchLo = j["pitch"][0].f(); pitchHi = j["pitch"][1].f(); }
}

std::string forgePrompt(const Clip& c, const std::string& style) {
    if (c.kimodo.isObj() && c.kimodo.has("prompt")) return c.kimodo.str("prompt", "");
    // "does"：只寫動作，主詞（拿著什麼武器的人）由引擎照 style 補上；@R／@L／@B 會換成武器的說法
    std::string hint = c.kimodo.isObj() && c.kimodo.has("does") ? c.kimodo.str("does", "") : c.hint;
    if (hint.empty()) return "";
    struct S { const char* style; const char* who; const char* r; const char* l; const char* b; };
    static const S TAB[] = {
        {"spear", "A person holding a long spear with both hands ", "the spear", "the spear", "the spear"},
        {"greatsword", "A strong person holding a huge heavy sword with both hands ", "the huge sword", "the huge sword", "the huge sword"},
        {"sword", "A person holding a sword in the right hand ", "the sword", "the left hand", "the sword"},
        {"dual", "A person holding a dagger in each hand ", "the right dagger", "the left dagger", "both daggers"},
        {"bow", "A person holding a bow in the left hand ", "the bow", "the bow", "the bow"},
        {"shield", "A person with a sword in the right hand and a shield on the left arm ", "the sword", "the shield", "the sword and the shield"},
        {"rifle", "A person holding a rifle with both hands ", "the rifle", "the rifle", "the rifle"},
        {"pistol", "A person holding a pistol in the right hand ", "the pistol", "the left hand", "the pistol"},
        {"unarmed", "A person ", "the right fist", "the left fist", "both fists"},
    };
    const S* t = &TAB[8];
    for (auto& e : TAB) if (style == e.style) { t = &e; break; }
    std::string out = t->who;
    for (size_t i = 0; i < hint.size(); i++) {
        if (hint[i] == '@' && i + 1 < hint.size()) { char w = hint[++i]; out += w == 'L' ? t->l : w == 'B' ? t->b : t->r; }
        else out += hint[i];
    }
    return out;
}

f32 ForgeJob::timeOf(int g) const {
    if (clip->loop) return (g - pre) / (30.0f * stretch);          // 循環：可以是負的、可以超過一圈
    return mclamp((g - pre) / (30.0f * stretch), 0.0f, clip->duration);
}

bool forgePlan(ForgeJob& J, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    if (!J.clip || !J.sk || J.clip->frames.size() < 2 || J.clip->duration <= 0) return fail("動作是空的");
    const Clip& c = *J.clip;
    const Skeleton& sk = *J.sk;
    J.map.init(sk);
    const f32 D = c.duration;
    f32 st = J.o.stretch > 0 ? J.o.stretch : c.loop ? 1.0f : mclamp(1.4f / D, 1.0f, 2.0f);
    int pre = c.loop ? 0 : J.o.pre >= 0 ? J.o.pre : 8, post = c.loop ? 0 : J.o.post >= 0 ? J.o.post : 10;
    int N = (int)(D * 30 * st + 0.5f) + 1;
    if (N < 3) N = 3;
    if (pre + N + post > 300) N = (int)(D * 30 + 0.5f) + 1;      // 放慢之後太長：照原速
    if (pre + N + post > 300) return fail("動作太長：Kimodo 一次最多生成 300 格（10 秒）");
    st = (N - 1) / (D * 30);
    int cycles = 1;
    bool moving = false;
    if (c.loop) { ForgeRoot a = rootAtTime(J, 0), b = rootAtTime(J, D); moving = sq(b.fwd - a.fwd) + sq(b.side - a.side) > 0.05f * 0.05f; }
    // 會移動的循環預設走「自然循環」：不釘邊界的姿勢（硬把模型拉過一個程序化的姿勢，每一圈的邊界都會頓一下）
    // （側移例外：只給根路線的話模型常常拖著一隻腳滑過去，釘住邊界的姿勢反而每一步都踩得出來）
    bool sideways = false;
    if (c.loop) { ForgeRoot a = rootAtTime(J, 0), b = rootAtTime(J, D); sideways = mabs(b.side - a.side) > mabs(b.fwd - a.fwd); }
    bool natural = c.loop && (J.o.loop == "natural" || (J.o.loop != "keyed" && moving && !sideways)) && N - 1 >= 8 && N - 1 <= 150;
    int T = pre + N + post;
    if (natural) {
        pre = 0;
        T = mclamp(4 * (N - 1) + 30, 100, 300);                    // 夠模型走出三、四圈，再從裡面挑
        cycles = (T - 1) / (N - 1);
    } else if (c.loop) {
        cycles = J.o.cycles > 0 ? J.o.cycles : N - 1 >= 72 ? 1 : (mmax(3, (int)mceil(72.0f / (N - 1))) | 1);     // 短的循環一次生成好幾圈，取正中間那一圈
        while (cycles > 1 && cycles * (N - 1) + 1 > 300) cycles -= 2;
        if (cycles < 1) cycles = 1;
        // 只生成一圈的：前後各多生成幾格，接縫才有「下一圈的開頭」可以交叉淡化
        pre = cycles == 1 ? mmax(0, mmin(10, (300 - N) / 2)) : 0;
        T = cycles * (N - 1) + 1 + 2 * pre;
    }
    if (T > 300) return fail("動作太長：Kimodo 一次最多生成 300 格（10 秒）");
    J.T = T; J.pre = pre; J.N = N; J.cycles = cycles; J.stretch = st; J.natural = natural; J.moving = moving;
    J.take0 = natural ? 0 : c.loop ? pre + (cycles / 2) * (N - 1) : pre;
    J.rootPull = J.o.rootPull >= 0 ? J.o.rootPull : natural ? 1.0f : J.o.pull;

    J.root.resize(T); J.rig.resize(T); J.proc.resize(T); J.soma.resize(T);
    J.con.assign(T, 0); J.hold.assign(T, 0);
    for (int g = 0; g < T; g++) J.root[g] = rootAtTime(J, J.timeOf(g));
    J.topSpeed = J.trimmed = 0;
    if (!c.loop) {            // 根路線限速（見 ForgeOpts::maxSpeed）
        const f32 lim = J.o.maxSpeed / 30.0f;
        std::vector<ForgeRoot> raw = J.root;
        f32 cf = 0, cs = 0;
        for (int g = 1; g < T; g++) {
            f32 df = raw[g].fwd - raw[g - 1].fwd, ds = raw[g].side - raw[g - 1].side, l = msqrt(df * df + ds * ds);
            J.topSpeed = mmax(J.topSpeed, l * 30);
            if (lim > 0 && l > lim) { f32 k = 1 - lim / l; cf += df * k; cs += ds * k; }
            J.root[g].fwd = raw[g].fwd - cf; J.root[g].side = raw[g].side - cs;
        }
        J.trimmed = msqrt(cf * cf + cs * cs);
        if (J.trimmed < 0.25f) { J.root = raw; J.trimmed = 0; }       // 只超過一點點的不動（差不到一步）
    }
    for (int g = 0; g < T; g++) {
        f32 t = J.timeOf(g);
        J.rig[g] = c.at(t);
        rigSolve(sk, J.rig[g], J.proc[g]);
        somaFromPose(J.map, sk, J.proc[g], J.root[g], J.soma[g]);
        const RigPose& rp = J.rig[g];
        int offh = rp[RP_OFFHAND] > 0.5f ? 0 : rp[RP_OFFHAND] < -0.5f ? 1 : -1;
        bool hl = rp[RP_WEAPON2] > 0.5f || offh == 0, hr = rp[RP_WEAPON] > 0.5f || offh == 1;
        if (J.o.arms == "all") hl = hr = true;
        if (J.o.arms == "free") hl = hr = false;
        J.hold[g] = (u8)((hl ? 1 : 0) | (hr ? 2 : 0));
    }
    J.heading0 = somaHeading(J.soma[0]);

    J.obs.assign((size_t)T * SOMA_D, 0.0f); J.mask.assign((size_t)T * SOMA_D, 0.0f);
    auto row = [&](int g) { return ConRow{&J.obs[(size_t)g * SOMA_D], &J.mask[(size_t)g * SOMA_D]}; };
    auto body = [&](int g) { row(g).body(J.soma[g]); J.con[g] |= 8 | 1; };
    auto key = [&](int g, bool rootY, bool hands) {
        if (J.con[g] & 8) return;
        ConRow r = row(g);
        r.root(J.soma[g], rootY, true); J.con[g] |= 1;
        if (!hands) return;
        if (J.hold[g] & 1) { r.hand(J.soma[g], 0); J.con[g] |= 2; }
        if (J.hold[g] & 2) { r.hand(J.soma[g], 1); J.con[g] |= 4; }
    };
    if (!c.loop) {
        body(0);
        if (pre > 0) body(pre);
        body(T - 1);
        int every = J.o.keyEvery > 0 ? J.o.keyEvery : 3;
        for (int g = every; g < N - 1; g += every) key(pre + g, true, true);
        if (post > 0) key(pre + N - 1, true, true);
    } else if (natural) {
        // 根：等速直線（一圈前後骨盆的連線）、朝向固定（一圈的平均）；高度不管，讓模型自己起伏。
        // 握著東西的手每幾格給一次（只靠引導、不硬拉），身體才會是「拿著武器跑」的樣子。
        const int Pc = N - 1;
        Vec3 c0 = J.soma[0].p[0], c1 = J.soma[Pc].p[0];
        // 朝向用角色的面向（站直的人放在根上量出來的），不用架式的骨盆方向：架式常常是側身的，
        // 照它給的話等於要求模型「身體斜著、往正前方走」，走出來會變成側著跳
        Pose rest;
        poseRest(sk, rest);
        SomaPose sr;
        somaFromPose(J.map, sk, rest, J.root[0], sr);
        J.heading0 = somaHeading(sr);
        f32 hc = mcos(J.heading0), hs = msin(J.heading0);
        int every = J.o.keyEvery;                      // 預設不約束手：給了手的位置，模型常常走成雙腳一起跳
        for (int g = 0; g < T; g++) {
            ConRow r = row(g);
            Vec3 p = c0 + (c1 - c0) * ((f32)g / Pc);
            r.o[0] = p.x; r.o[2] = p.z; r.o[3] = hc; r.o[4] = hs;
            r.m[0] = r.m[2] = r.m[3] = r.m[4] = 1;
            J.con[g] |= 1;
            if (every <= 0 || g % every) continue;
            if (J.hold[g] & 1) { r.hand(J.soma[g], 0); J.con[g] |= 2; }
            if (J.hold[g] & 2) { r.hand(J.soma[g], 1); J.con[g] |= 4; }
        }
    } else {
        for (int k = 0; k <= cycles; k++) body(pre + k * (N - 1));
        int every = J.o.keyEvery > 0 ? J.o.keyEvery : moving ? 6 : 12;
        for (int g = 1; g < T - 1; g++) {
            int ph = ((g - pre) % every + every) % every;
            if (moving) key(g, g % 3 == 0, ph == 0);                   // 走、跑：每一格都給根的路線，速度才會固定
            else if (ph == 0) key(g, true, true);
        }
    }
    return true;
}

// ---------------------------------------------------------------- 後處理

namespace {

// 貼地＋鎖腳（世界空間）：腳低而且慢的時候當作踩住，整段固定在同一點，前後 3 格漸變
void fixFeet(const ForgeJob& J, std::vector<Pose>& W) {
    const Skeleton& sk = *J.sk;
    const int T = (int)W.size();
    const f32 k = J.map.k;
    const int TOE[2] = {B_TOE_L, B_TOE_R}, FOOT[2] = {B_FOOT_L, B_FOOT_R}, SHIN[2] = {B_SHIN_L, B_SHIN_R}, THIGH[2] = {B_THIGH_L, B_THIGH_R};
    f32 toeRest[2], footRest[2];
    for (int s = 0; s < 2; s++) { toeRest[s] = sk.rest[TOE[s]].y; footRest[s] = sk.rest[FOOT[s]].y; }
    std::vector<Vec3> toe[2], ank[2];
    auto joints = [&]() {
        for (int s = 0; s < 2; s++) { toe[s].resize(T); ank[s].resize(T); }
        Vec3 j[B_COUNT];
        for (int f = 0; f < T; f++) {
            poseJoints(sk, W[f], j);
            for (int s = 0; s < 2; s++) { toe[s][f] = j[TOE[s]]; ank[s][f] = j[FOOT[s]]; }
        }
    };
    joints();
    // 整段往上或往下挪，讓踩得最低的那些格剛好在地面（取第 12 百分位，騰空的格不算）
    std::vector<f32> low;
    for (int f = 0; f < T; f++) {
        if (J.root[f].up > 0.02f) continue;
        f32 l = 1e9f;
        for (int s = 0; s < 2; s++) l = mmin(l, mmin(toe[s][f].y - toeRest[s], ank[s][f].y - footRest[s]));
        low.push_back(l);
    }
    if (!low.empty()) {
        std::sort(low.begin(), low.end());
        f32 shift = low[(size_t)(0.12f * (low.size() - 1))];
        for (int f = 0; f < T; f++) W[f].hips.y -= shift;
        joints();
    }
    std::vector<Vec3> want[2];
    for (int s = 0; s < 2; s++) {
        const std::vector<Vec3>& t = toe[s];
        std::vector<u8> hold(T, 0);
        for (int f = 0; f < T; f++) {
            int a = mmax(f - 1, 0), b = mmin(f + 1, T - 1);
            if (f == 0) { a = 0; b = mmin(2, T - 1); }
            if (f == T - 1) { a = mmax(T - 3, 0); b = T - 1; }
            Vec3 d = t[b] - t[a];
            f32 v = msqrt(d.x * d.x + d.z * d.z) / mmax(b - a, 1);
            hold[f] = t[f].y - toeRest[s] < 0.045f * k && v < 0.022f * k;
        }
        std::vector<Vec3> off(T, Vec3(0));
        std::vector<f32> wgt(T, 0.0f);
        for (int i = 0; i < T;) {
            if (!hold[i]) { i++; continue; }
            int j = i;
            while (j + 1 < T && hold[j + 1]) j++;
            if (j - i >= 3) {
                std::vector<f32> xs, zs;
                for (int f = i; f <= j; f++) { xs.push_back(t[f].x); zs.push_back(t[f].z); }
                std::sort(xs.begin(), xs.end()); std::sort(zs.begin(), zs.end());
                Vec3 p(xs[xs.size() / 2], 0, zs[zs.size() / 2]);
                for (int f = mmax(0, i - 3); f < mmin(T, j + 4); f++) {
                    f32 w = f >= i && f <= j ? 1.0f : 1.0f - (f < i ? i - f : f - j) / 4.0f;
                    if (w > wgt[f]) {
                        wgt[f] = w;
                        const Vec3& ref = t[mclamp(f, i, j)];
                        off[f] = Vec3(p.x - ref.x, 0, p.z - ref.z);
                    }
                }
            }
            i = j + 1;
        }
        want[s].resize(T);
        for (int f = 0; f < T; f++) {
            Vec3 a = ank[s][f] + off[f] * wgt[f];
            a.y = mmax(a.y, footRest[s] - 0.005f * k);
            f32 toeY = t[f].y + (a.y - ank[s][f].y);                  // 腳尖不可以穿地
            a.y += mmax(toeRest[s] - 0.01f * k - toeY, 0.0f);
            want[s][f] = a;
        }
    }
    for (int f = 0; f < T; f++)
        for (int s = 0; s < 2; s++) poseLimbIk(sk, W[f], THIGH[s], SHIN[s], FOOT[s], want[s][f], rot(W[f].rot[THIGH[s]], Vec3(0, 0, -1)) * 0.05f);
}

// Kimodo 的頭多半垂著：把臉抬平，並盡量看向角色的正前方（模型空間）
void fixLook(const ForgeJob& J, std::vector<Pose>& M) {
    const int n = (int)M.size();
    std::vector<Vec3> g(n), f0(n);
    for (int i = 0; i < n; i++) {
        Vec3 f = rot(M[i].rot[B_HEAD], Vec3(0, 0, -1)), fc = rot(M[i].rot[B_CHEST], Vec3(0, 0, -1));
        f32 yaw = matan2(f.x, -f.z), pitch = masin(f.y), cy = matan2(fc.x, -fc.z);
        f32 rel = mwrapPi(0 - cy);                                   // 正前方相對胸口的角度，脖子最多轉 72 度
        f32 want = cy + mclamp(rel, -1.25f, 1.25f);
        want = yaw + mwrapPi(want - yaw) * J.o.lookPull;
        f32 wp = mclamp(pitch, J.o.pitchLo * DEG, J.o.pitchHi * DEG);
        g[i] = Vec3(msin(want) * mcos(wp), msin(wp), -mcos(want) * mcos(wp));
        f0[i] = f;
    }
    gauss(g, 1.5f, J.clip->loop);
    for (int i = 0; i < n; i++) {
        Quat q = qbetween(f0[i], norm(g[i]));
        M[i].rot[B_NECK] = norm(slerp(Quat(), q, 0.5f) * M[i].rot[B_NECK]);
        M[i].rot[B_HEAD] = norm(q * M[i].rot[B_HEAD]);
    }
}

// 整段姿勢沿時間磨順（骨盆位置與每根骨頭的旋轉）。原地的循環（待機、防禦…）動得很慢，
// 釘住姿勢的那幾格會留下一公分左右的小抖動，磨掉看不出差別、接縫也跟著順了。
void smoothPoses(std::vector<Pose>& M, f32 sigma, bool wrap) {
    const int n = (int)M.size();
    if (n < 3 || sigma <= 0) return;
    const int r = (int)mceil(sigma * 3), m = n - 1;
    wrap = wrap && m >= 2;
    std::vector<f32> k(2 * r + 1);
    for (int i = 0; i <= 2 * r; i++) k[i] = mexp(-0.5f * sq((i - r) / sigma));
    std::vector<Pose> out(n);
    for (int i = 0; i < n; i++) {
        Vec3 h(0);
        f32 acc[B_COUNT][4] = {};
        f32 sum = 0;
        for (int d = -r; d <= r; d++) {
            const Pose& p = M[wrap ? ((i + d) % m + m) % m : mclamp(i + d, 0, n - 1)];
            f32 w = k[d + r];
            sum += w;
            h = h + p.hips * w;
            for (int b = 0; b < B_COUNT; b++) {
                const Quat& q = p.rot[b]; const Quat& c = M[i].rot[b];
                f32 sgn = q.x * c.x + q.y * c.y + q.z * c.z + q.w * c.w < 0 ? -w : w;
                acc[b][0] += q.x * sgn; acc[b][1] += q.y * sgn; acc[b][2] += q.z * sgn; acc[b][3] += q.w * sgn;
            }
        }
        out[i].hips = h * (1.0f / sum);
        for (int b = 0; b < B_COUNT; b++) out[i].rot[b] = norm(Quat(acc[b][0], acc[b][1], acc[b][2], acc[b][3]));
    }
    if (wrap) out[m] = out[0];
    M.swap(out);
}

// 握著東西的手貼回編排的位置（模型空間）。M[i] 對應生成的第 g0+i 格。
// 目標：主手＝程序化姿勢的手腕；另一隻手＝武器上它該握的那一點（程序化的手臂搆不到時也以那一點為準）。
// 先把整條武器的路線平移到主手（與各拿各的手）搆得到的地方（位移量磨順），再做 IK：主手先到位，另一隻手再照主手手上的武器去握。
void fixArms(const ForgeJob& J, std::vector<Pose>& M, int g0, f32* missOut, f32* fitOut) {
    const Skeleton& sk = *J.sk;
    const int n = (int)M.size();
    const int UA[2] = {B_UARM_L, B_UARM_R}, FA[2] = {B_FARM_L, B_FARM_R}, HA[2] = {B_HAND_L, B_HAND_R};
    std::vector<Vec3> tw[2], sh[2];
    std::vector<Quat> tq[2];
    std::vector<f32> hw[2];
    std::vector<i8> offSide(n, -1);
    std::vector<Vec3> along(n), w0(n);
    std::vector<f32> nominal(n, 0.0f);
    std::vector<u8> slide(n, 0);
    f32 reach[2];
    Vec3 j[B_COUNT];
    for (int s = 0; s < 2; s++) {
        tw[s].resize(n); sh[s].resize(n); tq[s].resize(n); hw[s].resize(n);
        reach[s] = (len(sk.rest[FA[s]] - sk.rest[UA[s]]) + len(sk.rest[HA[s]] - sk.rest[FA[s]])) * 0.995f;
    }
    bool any = false;
    for (int i = 0; i < n; i++) {
        int g = mclamp(g0 + i, 0, J.T - 1);
        poseJoints(sk, J.proc[g], j);
        for (int s = 0; s < 2; s++) { tw[s][i] = j[HA[s]]; tq[s][i] = J.proc[g].rot[HA[s]]; hw[s][i] = (J.hold[g] >> s) & 1 ? 1.0f : 0.0f; any |= hw[s][i] > 0; }
        Vec3 w;
        int off = offhandWrist(sk, J.rig[g], J.proc[g], w);
        if (off >= 0 && hw[off][i] > 0) {
            // 另一隻手：記下「握距為 0 時手腕在哪、武器朝哪、編排的握距」，之後照鍛造出來的肩膀位置重新算要握在哪
            tw[off][i] = w; offSide[i] = (i8)off;
            int main = 1 - off, pb = main ? B_PROP_R : B_PROP_L, mode = (int)(J.rig[g][main ? RP_WEAPON : RP_WEAPON2] + 0.5f);
            Quat pq = norm(J.proc[g].rot[pb] * sk.restRot[pb]);
            along[i] = rot(pq, J.rig[g][RP_OFFHAND] < 0 ? Vec3(0, 0, 1) : mode == 2 ? Vec3(0, 0, -1) : Vec3(0, 1, 0));
            w0[i] = j[pb] - rot(J.proc[g].rot[HA[off]], sk.grip[off] - sk.rest[HA[off]]);
            nominal[i] = J.rig[g][RP_OFF_DIST] * sk.height;
            slide[i] = J.rig[g][RP_OFFHAND] > 0;
        }
        poseJoints(sk, M[i], j);
        for (int s = 0; s < 2; s++) sh[s][i] = j[UA[s]];
    }
    *missOut = *fitOut = 0;
    if (!any) return;
    for (int s = 0; s < 2; s++) {                    // 抓住、放開的前後漸變
        gauss1(hw[s], 1.0f, J.clip->loop);
        for (auto& w : hw[s]) w = w < 0.02f ? 0.0f : w > 0.98f ? 1.0f : w;
    }
    std::vector<Vec3> off(n, Vec3(0));
    for (int it = 0; it < 3; it++) {
        std::vector<Vec3> cor(n, Vec3(0));
        for (int r = 0; r < 12; r++)
            for (int s = 0; s < 2; s++)
                for (int i = 0; i < n; i++) {
                    if (hw[s][i] <= 0) continue;
                    Vec3 target = tw[s][i] + off[i] + cor[i];
                    if (offSide[i] == s) {                                    // 另一隻手：先滑把，還是搆不到才挪武器
                        Vec3 base = w0[i] + off[i] + cor[i];
                        f32 d = slide[i] ? offhandSlide(base - sh[s][i], along[i], nominal[i], reach[s] * 0.975f, sk.scale) : nominal[i];
                        target = base + along[i] * d;
                    }
                    Vec3 v = sh[s][i] - target;
                    f32 d = len(v);
                    if (d > reach[s]) cor[i] = cor[i] + v * ((d - reach[s]) / d * 0.7f * hw[s][i]);
                }
        gauss(cor, 1.2f, J.clip->loop);
        for (int i = 0; i < n; i++) off[i] = off[i] + cor[i];
    }
    if (J.clip->loop && n > 1) off[n - 1] = off[0];
    for (int i = 0; i < n; i++) {
        *fitOut = mmax(*fitOut, len(off[i]));
        int g = mclamp(g0 + i, 0, J.T - 1);
        int os = offSide[i];
        for (int pass = 0; pass < 2; pass++)          // 先主手（與各拿各的手），再另一隻手
            for (int s = 0; s < 2; s++) {
                f32 w = hw[s][i];
                if (w <= 0 || (s == os) != (pass == 1)) continue;
                poseJoints(sk, M[i], j);
                Quat before = M[i].rot[HA[s]];
                M[i].rot[HA[s]] = nlerp(before, tq[s][i], w);
                Vec3 want = tw[s][i] + off[i];
                if (pass == 1) { Vec3 ww; if (offhandWrist(sk, J.rig[g], M[i], ww) == s) want = ww; }
                f32 miss = poseLimbIk(sk, M[i], UA[s], FA[s], HA[s], lerp(j[HA[s]], want, w));
                if (w > 0.98f) *missOut = mmax(*missOut, miss);
                M[i].rot[B_PROP_R] = M[i].rot[B_HAND_R]; M[i].rot[B_PROP_L] = M[i].rot[B_HAND_L];
            }
        finishExtras(sk, M[i]);
    }
}

// 身體不要離角色的根太遠：招式的位移常常比真人快（半秒內衝出兩公尺），Kimodo 生成的人會落在後面，
// 畫面上的人就和打擊判定的位置對不上。這裡把「身體相對編排位置」的水平偏移限制在一個範圍內（超過的部分只留三成），
// 循環動作另外把整圈的平均偏移拿掉（人站在根的正上方）。在貼地、鎖腳之前做，腳會照新的位置重新踩。
f32 fixLag(const ForgeJob& J, std::vector<Pose>& W) {
    const int T = (int)W.size();
    const f32 r0 = 0.10f * J.map.k;
    std::vector<Vec3> d(T), sh(T);
    for (int g = 0; g < T; g++) {
        Vec3 want = rootPos(J.root[g]) + rot(yawQ(J.root[g].yaw), J.proc[g].hips);
        d[g] = Vec3(W[g].hips.x - want.x, 0, W[g].hips.z - want.z);
    }
    Vec3 mean(0);
    if (J.natural) {                                   // 自然循環：頭尾不算
        int a = mmin(12, T / 4), b = T - mmin(6, T / 4);
        for (int g = a; g < b; g++) mean = mean + d[g] * (1.0f / (b - a));
    } else if (J.clip->loop) {
        for (int i = 0; i < J.N - 1; i++) mean = mean + d[J.take0 + i] * (1.0f / (J.N - 1));
    }
    f32 worst = 0;
    for (int g = 0; g < T; g++) {
        Vec3 v = d[g] - mean;
        f32 l = len(v);
        Vec3 keep = l > r0 ? v * ((r0 + (l - r0) * 0.3f) / l) : v;
        sh[g] = keep - d[g];
        worst = mmax(worst, len(keep));
    }
    gauss(sh, 1.5f);
    for (int g = 0; g < T; g++) W[g].hips = W[g].hips + sh[g];
    return worst;
}

// 自然循環：整段生成（已經貼地鎖腳）換到模型空間之後，找出最像「一圈」的一段 [s, s+P]：頭尾的姿勢與速度最接近、
// 長度離編排的那一圈不要太遠；接縫用「下一圈的開頭」交叉淡化；把左腳伸到最前面（落地）的那一格轉到第 0 格
// （編排的步態在第 0 格左腳落地，腳步聲的事件才對得上）；最後壓成編排的格數。
bool naturalLoop(const ForgeJob& J, const std::vector<Pose>& W, std::vector<Pose>& M, ForgeTake& out) {
    const Skeleton& sk = *J.sk;
    const int T = (int)W.size(), N = J.N, Pc = N - 1, B = B_BODY;
    std::vector<Pose> A(T);
    std::vector<Vec3> jj((size_t)T * B);
    Vec3 j[B_COUNT];
    for (int g = 0; g < T; g++) {
        worldToModel(W[g], J.root[g], A[g]);
        poseJoints(sk, A[g], j);
        for (int b = 0; b < B; b++) jj[(size_t)g * B + b] = j[b];
    }
    // 第 x 格（可以是小數）的關節位置與姿勢
    auto jointAt = [&](f32 x, int k) {
        int a = mclamp((int)mfloor(x), 0, T - 2);
        return lerp(jj[(size_t)a * B + k], jj[(size_t)(a + 1) * B + k], mclamp(x - a, 0.0f, 1.0f));
    };
    auto poseAtF = [&](f32 x, Pose& o) {
        int a = mclamp((int)mfloor(x), 0, T - 2);
        poseLerp(A[a], A[a + 1], mclamp(x - a, 0.0f, 1.0f), o);
    };
    auto diff = [&](f32 a, f32 b) {                    // 兩格差多少：位置，加上速度（當成 3 格的位移）
        f32 e = 0;
        for (int k = 0; k < B; k++) {
            Vec3 pa = jointAt(a, k), pb = jointAt(b, k);
            Vec3 va = jointAt(a + 1, k) - pa, vb = jointAt(b + 1, k) - pb;
            e += len2(pa - pb) + 9 * len2(va - vb);
        }
        return e / B;
    };
    auto seam = [&](f32 s, f32 P) {
        f32 e = 0;
        for (int w = 0; w < 3; w++) e += diff(s + w, s + P + w);
        return msqrt(e / 3);
    };
    const int K = mclamp(Pc / 3, 3, 8);                // 交叉淡化幾格（輸出的格數）
    const int lo = mmax(8, (int)(Pc * 0.7f + 0.5f)), hi = (int)(Pc * 1.45f + 0.5f);
    const int head = 12, tail = 6;
    f32 best = 1e9f, bestErr = 0;
    int bs = -1, bp = 0;
    for (int P = lo; P <= hi; P++)
        for (int s = head; s + P + (K * P + Pc - 1) / Pc + 3 + tail < T; s++) {
            f32 e = seam((f32)s, (f32)P);
            f32 score = e + 0.05f * mabs((f32)(P - Pc)) / Pc;
            if (score < best) { best = score; bs = s; bp = P; bestErr = e; }
        }
    if (bs < 0) { out.note = "生成的長度不夠截出一圈"; return false; }
    // 真正的週期很少剛好是整數格：在前後一格之內再找一次
    f32 Pf = (f32)bp;
    for (int q = -6; q <= 6; q++) {
        f32 P = bp + q * 0.125f;
        f32 e = seam((f32)bs, P);
        if (e < bestErr) { bestErr = e; Pf = P; }
    }
    out.period = (int)(Pf + 0.5f); out.loopErr = bestErr;
    if (bestErr > 0.2f * J.map.k) { out.note = "沒有走出重複的步伐"; return false; }

    // 壓成編排的格數；開頭幾格和「下一圈的同一格」交叉淡化
    std::vector<Pose> L(Pc);
    for (int i = 0; i < Pc; i++) {
        f32 x = bs + i * Pf / Pc;
        poseAtF(x, L[i]);
        if (i < K) {
            f32 w = (f32)i / K; w = w * w * (3 - 2 * w);
            Pose next, own = L[i];
            poseAtF(x + Pf, next);
            poseLerp(next, own, w, L[i]);
        }
    }
    // 人站在根的正上方（和編排的平均位置一樣）
    Vec3 mean(0), pm(0);
    for (int i = 0; i < Pc; i++) { mean = mean + L[i].hips * (1.0f / Pc); pm = pm + J.proc[i].hips * (1.0f / Pc); }
    for (int i = 0; i < Pc; i++) { L[i].hips.x -= mean.x - pm.x; L[i].hips.z -= mean.z - pm.z; }
    // 行進方向（模型空間）
    Vec3 dw = rootPos(J.root[Pc]) - rootPos(J.root[0]);
    dw.y = 0;
    f32 cycleDist = len(dw);
    Vec3 dir = cycleDist > 1e-4f ? rot(conj(yawQ(J.root[0].yaw)), dw * (1.0f / cycleDist)) : Vec3(0, 0, -1);
    std::vector<f32> az[2];
    for (int k = 0; k < 2; k++) az[k].resize(Pc);
    for (int i = 0; i < Pc; i++) {
        poseJoints(sk, L[i], j);
        az[0][i] = dot(j[B_FOOT_L] - j[B_HIPS], dir); az[1][i] = dot(j[B_FOOT_R] - j[B_HIPS], dir);
    }
    // 腿有沒有真的在走：速度快的時候模型偶爾整個人定住往前滑，或是雙腳一起跳
    f32 ptp[2], mu[2] = {0, 0};
    for (int k = 0; k < 2; k++) {
        f32 mn = 1e9f, mx = -1e9f;
        for (f32 v : az[k]) { mn = mmin(mn, v); mx = mmax(mx, v); mu[k] += v / Pc; }
        ptp[k] = mx - mn;
    }
    f32 sxy = 0, sxx = 0, syy = 0;
    for (int i = 0; i < Pc; i++) { f32 x = az[0][i] - mu[0], y = az[1][i] - mu[1]; sxy += x * y; sxx += x * x; syy += y * y; }
    f32 corr = sxy / msqrt(mmax(sxx * syy, 1e-12f));
    f32 want = 0.3f * cycleDist * Pf / Pc;
    out.stride = mmin(ptp[0], ptp[1]);
    f32 pen = mmax(0.0f, want - out.stride) * 2 + mmax(0.0f, corr + 0.55f);
    if (out.stride < want * 0.35f) { out.note = "腿沒有跟著走（整個人滑過去）"; return false; }
    if (corr > 0.3f) { out.note = "兩隻腳同步（跳著走），不是一步一步走"; return false; }
    out.total += bestErr * 8 + pen + 0.3f * mabs(Pf - Pc) / Pc;
    // 左腳伸到最前面的那一格 → 第 0 格
    int f0 = 0;
    f32 mx = -1e9f;
    for (int i = 0; i < Pc; i++) {
        f32 v = az[0][(i + Pc - 1) % Pc] + 2 * az[0][i] + az[0][(i + 1) % Pc];
        if (v > mx) { mx = v; f0 = i; }
    }
    M.resize(N);
    for (int i = 0; i < Pc; i++) M[i] = L[(f0 + i) % Pc];
    M[N - 1] = M[0];
    return true;
}

}  // namespace

bool forgeFinish(const ForgeJob& J, const f32* rootPos, const f32* localRot, int frames, ForgeTake& out) {
    if (!J.clip || !J.sk || frames != J.T || J.T < 3) return false;
    const Skeleton& sk = *J.sk;
    const Clip& c = *J.clip;
    const int T = J.T;
    std::vector<SomaPose> sp(T);
    for (int g = 0; g < T; g++) somaFk(rootPos + (size_t)g * 3, localRot + (size_t)g * SOMA_J * 4, sp[g]);

    // ── 評分：用模型原始的輸出（需要修正得越少越好）
    {
        f32 key = 0, all = 0, rootE = 0; int nk = 0, na = 0, nr = 0;
        for (int g = 0; g < T; g++) {
            bool inClip = c.loop || (g >= J.pre && g < J.pre + J.N);
            for (int s = 0; s < 2; s++) {
                int h = s ? S_HAND_R : S_HAND_L;
                f32 e = len(sp[g].p[h] - J.soma[g].p[h]);
                if ((J.con[g] & (2 << s)) && !(J.con[g] & 8)) { key += e; nk++; }
                if (inClip && ((J.hold[g] >> s) & 1)) { all += e; na++; }
            }
            if (J.natural) { const f32* o = &J.obs[(size_t)g * SOMA_D]; rootE += msqrt(sq(sp[g].p[0].x - o[0]) + sq(sp[g].p[0].z - o[2])); nr++; }
            else if ((J.con[g] & 1) && !(J.con[g] & 8)) { rootE += len(sp[g].p[0] - J.soma[g].p[0]); nr++; }
        }
        f32 slip = 0; int low = 0;
        for (int g = 1; g < T; g++)
            for (int t : {(int)S_TOE_L, (int)S_TOE_R}) {
                if (sp[g].p[t].y >= 0.06f) continue;
                Vec3 d = sp[g].p[t] - sp[g - 1].p[t];
                slip += msqrt(d.x * d.x + d.z * d.z); low++;
            }
        std::vector<f32> acc;
        acc.reserve((size_t)T * SOMA_J);
        for (int g = 1; g + 1 < T; g++)
            for (int j = 0; j < SOMA_J; j++) acc.push_back(len(sp[g + 1].p[j] - sp[g].p[j] * 2.0f + sp[g - 1].p[j]));
        std::sort(acc.begin(), acc.end());
        out.key = nk ? key / nk : 0; out.all = na ? all / na : 0; out.rootErr = nr ? rootE / nr : 0;
        out.slip = slip / mmax(low, 1) * 100;
        out.jerk = acc.empty() ? 0 : acc[(size_t)(0.99f * (acc.size() - 1))] * 100;
        if (J.natural) out.key = out.all = 0;         // 自然循環沒有約束手（之後直接用 IK 擺），不拿來評分
        out.total = out.key * 6 + out.all * 4 + out.slip * 0.12f + out.jerk * 0.02f + out.rootErr * 3;
    }

    // ── 重定向到引擎骨架（世界空間），貼地、鎖腳
    std::vector<Pose> W(T);
    for (int g = 0; g < T; g++) somaToWorld(J.map, sk, sp[g], W[g]);
    out.lag = fixLag(J, W);
    if (J.o.feet) fixFeet(J, W);

    // ── 取出要用的那一段，換到模型空間（減掉根運動）
    const int N = J.N, g0 = J.take0;
    std::vector<Pose> M;
    if (J.natural) {
        if (!naturalLoop(J, W, M, out)) return false;
    } else {
        M.resize(N);
        for (int i = 0; i < N; i++) worldToModel(W[g0 + i], J.root[g0 + i], M[i]);
        if (c.loop && N > 4) {
            // 循環的接縫：最後一格之後模型其實還繼續生成了「下一圈的開頭」，把它交叉淡化進這一圈的開頭，
            // 位置和速度就都接得上（只在最後幾格硬補差值的話，速度會斷）
            int K = mmin(mmin(8, (N - 1) / 3), T - 1 - (g0 + N - 1));
            if (K >= 2) {
                for (int i = 0; i < K; i++) {
                    f32 w = (f32)i / K; w = w * w * (3 - 2 * w);
                    Pose next, own = M[i];
                    worldToModel(W[g0 + N - 1 + i], J.root[g0 + N - 1 + i], next);   // 根多走的那一圈在模型空間裡已經扣掉了
                    poseLerp(next, own, w, M[i]);
                }
            } else {                                  // 後面沒有多的格：只好在最後幾格補回頭尾的差
                int R = mmin(8, (N - 1) / 3);
                Vec3 dh = M[0].hips - M[N - 1].hips;
                Quat dq[B_COUNT];
                for (int b = 0; b < B_COUNT; b++) dq[b] = norm(M[0].rot[b] * conj(M[N - 1].rot[b]));
                for (int i = 1; i <= R; i++) {
                    f32 w = (f32)i / R; w = w * w * (3 - 2 * w);
                    Pose& p = M[N - 1 - R + i];
                    p.hips = p.hips + dh * w;
                    for (int b = 0; b < B_COUNT; b++) p.rot[b] = norm(slerp(Quat(), dq[b].w < 0 ? Quat(-dq[b].x, -dq[b].y, -dq[b].z, -dq[b].w) : dq[b], w) * p.rot[b]);
                }
            }
            M[N - 1] = M[0];
            if (!J.moving) smoothPoses(M, 2.0f, true);
        }
    }
    if (J.o.look) fixLook(J, M);
    fixArms(J, M, g0, &out.miss, &out.fit);
    if (c.loop) { M[N - 1] = M[0]; }
    out.total += out.miss * 2 + out.fit * 1.5f;

    // ── 壓回動作原本的時間軸，存成和身材無關的 PoseKey
    const f32 leg = sk.thigh + sk.shin;
    const size_t F = c.frames.size();
    out.keys.resize(F);
    for (size_t i = 0; i < F; i++) {
        f32 t = mmin((f32)i / c.fps, c.duration);
        f32 g = mclamp(t * 30.0f * J.stretch, 0.0f, (f32)(N - 1));
        int a = mmin((int)g, N - 2);
        f32 u = g - a;
        PoseKey& k = out.keys[i];
        k.hips = (lerp(M[a].hips, M[a + 1].hips, u) - sk.rest[B_HIPS]) * (1.0f / leg);
        for (int b = 0; b < B_BODY; b++) k.rot[b] = nlerp(M[a].rot[b], M[a + 1].rot[b], u);
    }
    return true;
}

}  // namespace mo
