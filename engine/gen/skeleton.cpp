#include "skeleton.h"

#include <string.h>

namespace mo {

const i8 BONE_PARENT[B_COUNT] = {
    -1, B_HIPS, B_SPINE, B_CHEST, B_NECK,
    B_CHEST, B_CLAV_L, B_UARM_L, B_FARM_L,
    B_CHEST, B_CLAV_R, B_UARM_R, B_FARM_R,
    B_HIPS, B_THIGH_L, B_SHIN_L, B_FOOT_L,
    B_HIPS, B_THIGH_R, B_SHIN_R, B_FOOT_R,
    B_HAND_R, B_HAND_L, B_CHEST};
const char* const BONE_NAME[B_COUNT] = {
    "hips", "spine", "chest", "neck", "head",
    "clavL", "upperArmL", "foreArmL", "handL",
    "clavR", "upperArmR", "foreArmR", "handR",
    "thighL", "shinL", "footL", "toeL",
    "thighR", "shinR", "footR", "toeR",
    "propR", "propL", "back"};
int boneByName(const char* name) {
    for (int i = 0; i < B_COUNT; i++) if (!strcmp(BONE_NAME[i], name)) return i;
    return -1;
}

void Skeleton::build(const BodyShape& s) {
    f32 H = s.height;
    height = H;
    f32 legK = mclamp(s.legs, 0.8f, 1.2f);
    f32 hipY = 0.530f * H * legK;                  // 髖關節高度
    f32 torso = H * (1 - 0.13f * s.head) - hipY;   // 髖關節到頭底
    hipHeight = hipY + 0.03f * H;
    f32 shW = 0.118f * H * s.shoulders * mlerp(1.0f, 0.90f, s.female) * mlerp(0.95f, 1.08f, s.build);
    f32 hipW = 0.052f * H * s.hips * mlerp(1.0f, 1.10f, s.female);
    stanceHalf = hipW * 1.25f;
    ankle = 0.045f * H;
    thigh = (hipY - ankle) * 0.515f;
    shin = (hipY - ankle) - thigh;
    upperArm = 0.168f * H * s.arms;
    foreArm = 0.148f * H * s.arms;
    footLen = 0.14f * H;
    rest[B_HIPS] = {0, hipHeight, 0};
    rest[B_SPINE] = {0, hipY + torso * 0.20f, 0.004f * H};
    rest[B_CHEST] = {0, hipY + torso * 0.46f, 0.008f * H};
    rest[B_NECK] = {0, hipY + torso * 0.86f, 0.004f * H};
    rest[B_HEAD] = {0, hipY + torso * 1.0f, -0.004f * H};
    headTop = {0, H, 0};
    eye = {0, rest[B_HEAD].y + 0.062f * H * s.head, -0.05f * H * s.head};
    f32 shY = hipY + torso * 0.80f;
    for (int side = 0; side < 2; side++) {
        f32 sx = side ? 1.0f : -1.0f;
        int cl = side ? B_CLAV_R : B_CLAV_L, ua = side ? B_UARM_R : B_UARM_L, fa = side ? B_FARM_R : B_FARM_L, ha = side ? B_HAND_R : B_HAND_L, pr = side ? B_PROP_R : B_PROP_L;
        int th = side ? B_THIGH_R : B_THIGH_L, sn = side ? B_SHIN_R : B_SHIN_L, ft = side ? B_FOOT_R : B_FOOT_L, to = side ? B_TOE_R : B_TOE_L;
        Vec3 d = norm(Vec3(sx * 0.766f, -0.643f, 0));   // 斜向下 40°
        armDir[side] = d;
        armHinge[side] = norm(cross(d, Vec3(0, 0, -1)));
        rest[cl] = {sx * 0.022f * H, shY + 0.012f * H, 0.002f * H};
        rest[ua] = {sx * shW, shY, 0};
        rest[fa] = rest[ua] + d * upperArm;
        rest[ha] = rest[fa] + d * foreArm;
        grip[side] = rest[ha] + d * (0.045f * H);
        rest[pr] = grip[side];
        // 道具骨頭：-Z 沿著前臂指出去，+Y 是拳頭的拇指側（刀身的方向），手垂下時朝前
        Vec3 Y = Vec3(0, 0, -1), Z = -d, X = cross(Y, Z);
        restRot[pr] = qbasis(X, Y, Z);
        rest[th] = {sx * hipW, hipY, 0};
        rest[sn] = rest[th] + Vec3(0, -thigh, 0);
        rest[ft] = rest[sn] + Vec3(0, -shin, 0);
        rest[to] = rest[ft] + Vec3(0, -ankle * 0.65f, -footLen * 0.55f);
    }
    rest[B_BACK] = {0, shY, 0.07f * H};
}

void poseRest(const Skeleton& sk, Pose& p) {
    p.hips = sk.rest[B_HIPS];
    for (auto& q : p.rot) q = Quat();
}
void poseJoints(const Skeleton& sk, const Pose& p, Vec3* j) {
    j[B_HIPS] = p.hips;
    for (int b = 1; b < B_COUNT; b++) {
        int par = BONE_PARENT[b];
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

}  // namespace mo
