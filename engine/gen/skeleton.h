// 人形骨架：24 根骨頭。綁定姿勢是 A 字站姿（手臂斜向下 40°），面向 -Z，右手在 +X，腳踩在 y=0。
// 綁定姿勢下每根身體骨頭的旋轉都是單位旋轉，所以「骨頭的世界旋轉」就是「從綁定姿勢轉了多少」。
#pragma once
#include "../core/math.h"

namespace mo {

enum Bone : u8 {
    B_HIPS, B_SPINE, B_CHEST, B_NECK, B_HEAD,
    B_CLAV_L, B_UARM_L, B_FARM_L, B_HAND_L,
    B_CLAV_R, B_UARM_R, B_FARM_R, B_HAND_R,
    B_THIGH_L, B_SHIN_L, B_FOOT_L, B_TOE_L,
    B_THIGH_R, B_SHIN_R, B_FOOT_R, B_TOE_R,
    B_PROP_R, B_PROP_L, B_BACK, B_COUNT
};
extern const i8 BONE_PARENT[B_COUNT];
extern const char* const BONE_NAME[B_COUNT];
int boneByName(const char* name);   // 找不到回 -1

struct BodyShape {
    f32 height = 1.75f;
    f32 build = 0.5f;       // 0 瘦 … 1 壯
    f32 shoulders = 1.0f;   // 肩寬倍率
    f32 hips = 1.0f;        // 臀寬倍率
    f32 legs = 1.0f;        // 腿長倍率
    f32 arms = 1.0f;        // 手臂長倍率
    f32 head = 1.0f;        // 頭大小倍率
    f32 female = 0.0f;      // 0 男性比例 … 1 女性比例
    f32 belly = 0.0f;       // 肚子
};

struct Skeleton {
    Vec3 rest[B_COUNT];         // 綁定姿勢下各關節的位置（模型空間）
    Quat restRot[B_COUNT];      // 綁定姿勢下的旋轉（只有手上的道具骨頭不是單位旋轉）
    Vec3 armDir[2];             // 綁定姿勢的手臂方向（0 左、1 右）
    Vec3 armHinge[2];           // 手肘的轉軸
    f32 upperArm = 0.29f, foreArm = 0.26f, thigh = 0.43f, shin = 0.42f, ankle = 0.08f, footLen = 0.24f;
    f32 height = 1.75f, hipHeight = 0.98f, stanceHalf = 0.1f;
    Vec3 grip[2];               // 手握住東西的位置（道具骨頭的原點）
    Vec3 headTop, eye;
    void build(const BodyShape& s);
    Xf restXf(int b) const { return Xf(rest[b], restRot[b]); }
};

// 一個姿勢：髖部的位置，加上每根骨頭的「模型空間旋轉」（從綁定姿勢轉了多少）
struct Pose {
    Vec3 hips;
    Quat rot[B_COUNT];
};
void poseRest(const Skeleton& sk, Pose& p);
// 算出每根骨頭在模型空間的位置（關節位置）
void poseJoints(const Skeleton& sk, const Pose& p, Vec3* joints);
// 蒙皮矩陣：綁定姿勢的頂點 → 擺好姿勢的頂點
void poseSkin(const Skeleton& sk, const Pose& p, M34* out);
// 骨頭的模型空間變換（掛道具用）
Xf poseBone(const Skeleton& sk, const Pose& p, int bone);
void poseLerp(const Pose& a, const Pose& b, f32 t, Pose& out);
void poseBlendMask(const Pose& a, const Pose& b, const f32* weight, Pose& out);   // weight[B_COUNT]：每根骨頭取 b 的比例

}  // namespace mo
