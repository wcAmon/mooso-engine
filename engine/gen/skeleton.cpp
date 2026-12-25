#include "skeleton.h"

#include <string.h>

namespace mo {

#include "bodydata.inc"
static const f32 KIT_HEADH[KIT_NT] = {0.262f, 0.255f, 0.272f, 0.269f, 0.265f, 0.258f};   // 下巴到頭頂（成年男、成年女、男童、女童、老年男、老年女）

const i8 BONE_PARENT[B_COUNT] = {
    -1, B_HIPS, B_SPINE, B_SPINE2, B_CHEST, B_NECK,
    B_CHEST, B_CLAV_L, B_UARM_L, B_FARM_L, B_FARM_L,
    B_CHEST, B_CLAV_R, B_UARM_R, B_FARM_R, B_FARM_R,
    B_HIPS, B_THIGH_L, B_SHIN_L, B_FOOT_L,
    B_HIPS, B_THIGH_R, B_SHIN_R, B_FOOT_R,
    B_HAND_R, B_HAND_L, B_CHEST,
    B_CHEST, B_CHEST, B_CHEST, B_CHEST, B_CHEST, B_CHEST, B_CHEST, B_CHEST};
const char* const BONE_NAME[B_COUNT] = {
    "hips", "spine", "spine2", "chest", "neck", "head",
    "clavL", "upperArmL", "foreArmL", "twistL", "handL",
    "clavR", "upperArmR", "foreArmR", "twistR", "handR",
    "thighL", "shinL", "footL", "toeL",
    "thighR", "shinR", "footR", "toeR",
    "propR", "propL", "back",
    "aux0", "aux1", "aux2", "aux3", "aux4", "aux5", "aux6", "aux7"};
int boneByName(const char* name) {
    for (int i = 0; i < B_COUNT; i++) if (!strcmp(BONE_NAME[i], name)) return i;
    return -1;
}

int kitVerts() { return KIT_NV; }
int kitQuads() { return KIT_NQ; }
const u16* kitQuad(int q) { return KIT_QUAD[q]; }
const u8* kitSkin(int v) { return KIT_SKIN[v]; }
Vec3 kitPos(const BodyWarp& w, int v) {
    Vec3 p(0);
    for (int t = 0; t < KIT_NT; t++) if (w.typeW[t] != 0) p = p + Vec3(KIT_POS[t][v][0], KIT_POS[t][v][1], KIT_POS[t][v][2]) * (w.typeW[t] * 1e-4f);
    return p;
}
Vec3 kitWarped(const BodyWarp& w, int v) {
    Vec3 p = kitPos(w, v), o(0);
    const u8* s = KIT_SKIN[v];
    for (int k = 0; k < 3; k++) if (s[3 + k]) o = o + w.apply(s[k], p) * (s[3 + k] / 255.0f);
    return o;
}

namespace {
// 0.5 是樣板本來的樣子；往 0 走到 lo、往 1 走到 hi
f32 around(f32 t, f32 lo, f32 hi) { return t < 0.5f ? mlerp(lo, 1.0f, t * 2) : mlerp(1.0f, hi, (t - 0.5f) * 2); }
void setM(f32* m, f32 x, f32 y, f32 z) { for (int i = 0; i < 9; i++) m[i] = 0; m[0] = x; m[4] = y; m[8] = z; }
void setLimb(f32* m, Vec3 d, f32 ln, f32 th) {
    f32 v[3] = {d.x, d.y, d.z};
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) m[r * 3 + c] = (r == c ? th : 0.0f) + (ln - th) * v[r] * v[c];
}
}  // namespace

void bodyWarp(const BodyShape& s, BodyWarp& w) {
    f32 child = msat(s.child), elder = msat(s.elder) * (1 - child), adult = 1 - child - elder, f = msat(s.female);
    w.typeW[0] = adult * (1 - f); w.typeW[1] = adult * f;
    w.typeW[2] = child * (1 - f); w.typeW[3] = child * f;
    w.typeW[4] = elder * (1 - f); w.typeW[5] = elder * f;
    for (int j = 0; j < B_BODY; j++) {
        Vec3 p(0);
        for (int t = 0; t < KIT_NT; t++) p = p + Vec3(KIT_JOINT[t][j][0], KIT_JOINT[t][j][1], KIT_JOINT[t][j][2]) * (w.typeW[t] * 1e-4f);
        w.j0[j] = p;
    }
    f32 b = msat(s.build);
    f32 thick = around(b, 0.86f, 1.20f) * s.limbs, burly = around(b, 0.84f, 1.36f) * s.limbs, end = around(b, 0.93f, 1.16f) * s.hands;
    f32 wide = around(b, 0.94f, 1.15f), deep = around(b, 0.90f, 1.20f);
    f32 chestW = around(b, 0.95f, 1.30f) * s.shoulders, chestD = around(b, 0.92f, 1.28f), neckK = around(b, 0.92f, 1.30f);
    f32 trunk = 1.0f;
    for (int j = 0; j < B_BODY; j++) setM(w.M[j], 1, 1, 1);
    setM(w.M[B_HIPS], wide * s.hips, trunk, deep * (1 + s.belly * 0.12f));
    setM(w.M[B_SPINE], wide * mlerp(s.hips, s.shoulders, 0.35f), trunk, deep * (1 + s.belly * 0.2f));
    setM(w.M[B_SPINE2], mlerp(wide, chestW, 0.6f), trunk, mlerp(deep, chestD, 0.6f) * (1 + s.belly * 0.1f));
    setM(w.M[B_CHEST], chestW, trunk, chestD);
    setM(w.M[B_NECK], neckK, 1, neckK);
    f32 hk = s.head * around(b, 0.985f, 1.05f);
    setM(w.M[B_HEAD], hk, hk, hk);
    for (int side = 0; side < 2; side++) {
        int o = side ? 5 : 0, l = side ? 4 : 0;
        setM(w.M[B_CLAV_L + o], chestW, trunk, chestD);
        Vec3 du = norm(w.j0[B_FARM_L + o] - w.j0[B_UARM_L + o]), df = norm(w.j0[B_HAND_L + o] - w.j0[B_FARM_L + o]);
        setLimb(w.M[B_UARM_L + o], du, s.arms, burly);
        setLimb(w.M[B_FARM_L + o], df, s.arms, mlerp(burly, thick, 0.4f));
        setLimb(w.M[B_TWIST_L + o], df, s.arms, mlerp(burly, thick, 0.6f));
        setM(w.M[B_HAND_L + o], end, end, end);
        Vec3 dt = norm(w.j0[B_SHIN_L + l] - w.j0[B_THIGH_L + l]), ds = norm(w.j0[B_FOOT_L + l] - w.j0[B_SHIN_L + l]);
        setLimb(w.M[B_THIGH_L + l], dt, s.legs, thick);
        setLimb(w.M[B_SHIN_L + l], ds, s.legs, mlerp(thick, 1.0f, 0.3f));
        setM(w.M[B_FOOT_L + l], end, end, end);
        setM(w.M[B_TOE_L + l], end, end, end);
    }
    w.scale = 1;
    w.j1[0] = w.j0[0];
    for (int j = 1; j < B_BODY; j++) {
        int p = BONE_PARENT[j];
        Vec3 d = w.j0[j] - w.j0[p];
        const f32* m = w.M[p];
        w.j1[j] = w.j1[p] + Vec3(m[0] * d.x + m[1] * d.y + m[2] * d.z, m[3] * d.x + m[4] * d.y + m[5] * d.z, m[6] * d.x + m[7] * d.y + m[8] * d.z);
    }
    // 腳底還是踩在地上
    f32 dy = w.j0[B_FOOT_L].y * end - w.j1[B_FOOT_L].y;
    for (int j = 0; j < B_BODY; j++) w.j1[j].y += dy;
    // 等比縮放到指定的身高
    f32 top = 0;
    for (int v = 0; v < KIT_NV; v++) top = mmax(top, kitWarped(w, v).y);
    w.scale = s.height / mmax(top, 0.1f);
}

int Skeleton::addAux(int par, Vec3 at) {
    if (auxUsed >= B_AUX_N) return -1;
    int b = B_AUX0 + auxUsed++;
    parent[b] = (i8)par;
    rest[b] = at;
    return b;
}

void Skeleton::build(const BodyShape& s) {
    bodyWarp(s, warp);
    f32 H = s.height, k = warp.scale;
    height = H;
    scale = H / 1.78f;
    for (int b = 0; b < B_COUNT; b++) { parent[b] = BONE_PARENT[b]; restRot[b] = Quat(); }
    for (int b = 0; b < B_BODY; b++) rest[b] = warp.j1[b] * k;
    hipHeight = rest[B_HIPS].y;
    stanceHalf = rest[B_THIGH_R].x * 1.25f;
    ankle = rest[B_FOOT_L].y;
    thigh = dist(rest[B_THIGH_L], rest[B_SHIN_L]);
    shin = dist(rest[B_SHIN_L], rest[B_FOOT_L]);
    upperArm = dist(rest[B_UARM_L], rest[B_FARM_L]);
    foreArm = dist(rest[B_FARM_L], rest[B_HAND_L]);
    footLen = 0.152f * H;
    f32 handK = warp.M[B_HAND_L][0] * k, headK = warp.M[B_HEAD][0] * k;
    f32 hh = 0;
    for (int t = 0; t < KIT_NT; t++) hh += warp.typeW[t] * KIT_HEADH[t];
    headH = hh * headK;
    chin = rest[B_HEAD] + Vec3(0, -0.0524f, -0.0157f) * headK;
    headTop = {0, H, 0};
    eye = {0, chin.y + headH * 0.47f, chin.z - 0.085f * headK};
    for (int side = 0; side < 2; side++) {
        int o = side ? 5 : 0, l = side ? 4 : 0, pr = side ? B_PROP_R : B_PROP_L;
        Vec3 d = norm(rest[B_HAND_L + o] - rest[B_FARM_L + o]);
        armDir[side] = d;
        armHinge[side] = norm(cross(d, Vec3(0, 0, -1)));
        legDir[side][0] = norm(rest[B_SHIN_L + l] - rest[B_THIGH_L + l]);
        legDir[side][1] = norm(rest[B_FOOT_L + l] - rest[B_SHIN_L + l]);
        // 握點：沿著手指 8.5 公分、往掌心 2.8 公分（握住的東西從拳頭中間穿過去）
        Vec3 palm = norm(side ? Vec3(d.y, -d.x, 0) : Vec3(-d.y, d.x, 0));
        grip[side] = rest[B_HAND_L + o] + (d * 0.085f + palm * 0.028f + Vec3(0, 0, -0.004f)) * handK;
        rest[pr] = grip[side];
        // 道具骨頭：-Z 沿著前臂指出去，+Y 是拳頭的拇指側（刀身的方向），手垂下時朝前
        Vec3 Y = Vec3(0, 0, -1), Z = -d, X = cross(Y, Z);
        restRot[pr] = qbasis(X, Y, Z);
    }
    rest[B_BACK] = rest[B_CHEST] + Vec3(0, 0.150f, 0.092f) * k;
    for (int b = B_AUX0; b < B_COUNT; b++) rest[b] = rest[B_BACK];
    auxUsed = 0;
}

void poseRest(const Skeleton& sk, Pose& p) {
    p.hips = sk.rest[B_HIPS];
    for (auto& q : p.rot) q = Quat();
}
void poseJoints(const Skeleton& sk, const Pose& p, Vec3* j) {
    j[B_HIPS] = p.hips;
    for (int b = 1; b < B_COUNT; b++) {
        int par = sk.parent[b];
        j[b] = j[par] + rot(p.rot[par], sk.rest[b] - sk.rest[par]);
    }
}
void poseSkin(const Skeleton& sk, const Pose& p, M34* out) {
    Vec3 j[B_COUNT];
    poseJoints(sk, p, j);
    for (int b = 0; b < B_COUNT; b++) {
        // v' = j + R (v - rest)
        Mat4 m = mrot(p.rot[b]);
        Vec3 t = j[b] - rot(p.rot[b], sk.rest[b]);
        m.m[12] = t.x; m.m[13] = t.y; m.m[14] = t.z;
        out[b] = m34(m);
    }
}
Xf poseBone(const Skeleton& sk, const Pose& p, int bone) {
    Vec3 j[B_COUNT];
    poseJoints(sk, p, j);
    return Xf(j[bone], norm(p.rot[bone] * sk.restRot[bone]));
}
void poseLerp(const Pose& a, const Pose& b, f32 t, Pose& out) {
    out.hips = lerp(a.hips, b.hips, t);
    for (int i = 0; i < B_COUNT; i++) out.rot[i] = nlerp(a.rot[i], b.rot[i], t);
}
void poseBlendMask(const Pose& a, const Pose& b, const f32* w, Pose& out) {
    out.hips = lerp(a.hips, b.hips, w[B_HIPS]);
    for (int i = 0; i < B_COUNT; i++) out.rot[i] = w[i] <= 0 ? a.rot[i] : w[i] >= 1 ? b.rot[i] : nlerp(a.rot[i], b.rot[i], w[i]);
}

void poseTwist(const Skeleton& sk, Pose& p) {
    for (int s = 0; s < 2; s++) {
        int fa = s ? B_FARM_R : B_FARM_L, ha = s ? B_HAND_R : B_HAND_L, tw = s ? B_TWIST_R : B_TWIST_L;
        Quat rel = norm(conj(p.rot[fa]) * p.rot[ha]);
        Vec3 ax = sk.armDir[s];
        f32 d = rel.x * ax.x + rel.y * ax.y + rel.z * ax.z;
        f32 ang = mwrapPi(2 * matan2(d, rel.w));
        p.rot[tw] = norm(p.rot[fa] * qaxis(ax, ang * 0.5f));
    }
}

namespace {
// 兩段骨：回傳中間關節的位置；target 搆不到時會被拉回來
Vec3 twoBone(Vec3 a, Vec3& target, f32 l1, f32 l2, Vec3 pole, f32* miss = nullptr) {
    Vec3 d = target - a;
    f32 dist = len(d), mx = (l1 + l2) * 0.9995f, mn = mabs(l1 - l2) + 0.01f;
    Vec3 dir = dist > 1e-5f ? d * (1 / dist) : Vec3(0, -1, 0);
    if (miss) *miss = mmax(dist - mx, 0.0f);
    if (dist > mx) { dist = mx; target = a + dir * dist; }
    if (dist < mn) { dist = mn; target = a + dir * dist; }
    f32 x = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
    f32 h = msqrt(mmax(l1 * l1 - x * x, 0.0f));
    Vec3 pp = pole - dir * dot(pole, dir);
    if (len2(pp) < 1e-8f) pp = perp(dir);
    return a + dir * x + norm(pp) * h;
}
Quat frameTo(Vec3 d0, Vec3 h0, Vec3 d1, Vec3 h1) {
    h0 = norm(h0 - d0 * dot(h0, d0));
    h1 = h1 - d1 * dot(h1, d1);
    if (len2(h1) < 1e-8f) h1 = perp(d1);
    h1 = norm(h1);
    Quat a = qbasis(d0, h0, cross(d0, h0)), b = qbasis(d1, h1, cross(d1, h1));
    return norm(b * conj(a));
}
}  // namespace

f32 poseArmIk(const Skeleton& sk, Pose& p, int s, Vec3 wrist, Vec3 pole) {
    int cl = s ? B_CLAV_R : B_CLAV_L, ua = s ? B_UARM_R : B_UARM_L, fa = s ? B_FARM_R : B_FARM_L;
    Vec3 j[B_COUNT];
    poseJoints(sk, p, j);
    (void)cl;
    Vec3 sh = j[ua], target = wrist;
    f32 miss = 0;
    Vec3 elbow = twoBone(sh, target, sk.upperArm, sk.foreArm, pole, &miss);
    Vec3 d1 = norm(elbow - sh), d2 = norm(target - elbow);
    Vec3 n = cross(d1, d2);
    if (len2(n) < 1e-6f) n = cross(d1, pole);
    n = norm(n);
    p.rot[ua] = frameTo(sk.armDir[s], sk.armHinge[s], d1, n);
    p.rot[fa] = frameTo(sk.armDir[s], sk.armHinge[s], d2, n);
    return miss;
}
f32 poseLimbIk(const Skeleton& sk, Pose& p, int upper, int lower, int end, Vec3 target, Vec3 bias) {
    Vec3 j[B_COUNT];
    poseJoints(sk, p, j);
    Vec3 a = j[upper], e0 = j[lower], w0 = j[end];
    f32 l1 = len(sk.rest[lower] - sk.rest[upper]), l2 = len(sk.rest[end] - sk.rest[lower]);
    Vec3 d = target - a;
    f32 n = len(d);
    if (n < 1e-5f) return 0;
    f32 lim = (l1 + l2) * 0.998f;
    f32 L = mclamp(n, mabs(l1 - l2) + 0.02f, lim);
    d = d * (1.0f / n);
    Vec3 pv = (e0 - a) + bias;
    pv = pv - d * dot(pv, d);
    if (len2(pv) < 1e-10f) pv = perp(d);
    pv = norm(pv);
    f32 x = (l1 * l1 - l2 * l2 + L * L) / (2 * L);
    Vec3 e = a + d * x + pv * msqrt(mmax(l1 * l1 - x * x, 0.0f));
    Vec3 w = a + d * L;
    p.rot[upper] = norm(qbetween(e0 - a, e - a) * p.rot[upper]);
    p.rot[lower] = norm(qbetween(w0 - e0, w - e) * p.rot[lower]);
    return mmax(n - lim, 0.0f);
}
void poseLegIk(const Skeleton& sk, Pose& p, int s, Vec3 ankle, Vec3 pole) {
    int th = s ? B_THIGH_R : B_THIGH_L, sn = s ? B_SHIN_R : B_SHIN_L;
    Vec3 hipJ = p.hips + rot(p.rot[B_HIPS], sk.rest[th] - sk.rest[B_HIPS]);
    Vec3 knee = twoBone(hipJ, ankle, sk.thigh, sk.shin, pole);
    Vec3 d1 = norm(knee - hipJ), d2 = norm(ankle - knee);
    Vec3 n = cross(d1, d2);
    if (len2(n) < 1e-6f) n = cross(d1, pole) * -1.0f;
    n = norm(n);
    p.rot[th] = frameTo(sk.legDir[s][0], Vec3(-1, 0, 0), d1, n);
    p.rot[sn] = frameTo(sk.legDir[s][1], Vec3(-1, 0, 0), d2, n);
}

}  // namespace mo
