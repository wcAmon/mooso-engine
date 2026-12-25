// 姿勢求解器：用少量好懂的數字描述一個全身姿勢（RigPose），解成每根骨頭的旋轉（Pose）。
// 這些數字和身材無關（長度以身高為單位、角度用度），所以同一個動作可以套在任何體型的人物上。
//
// 角度慣例：yaw／az 正值＝往角色的右邊；el／pitch 正值＝往上；方向 (az, el)：(0,0) 是正前方，(90,0) 是右邊，(0,90) 是正上方。
// el 可以超過 ±90（例如 el=130 是「舉過頭頂再往後」），這樣揮動的弧線可以直接用線性內插走過頭頂或腳下。
#pragma once
#include "../gen/skeleton.h"

namespace mo {

enum RigField : u8 {
    RP_ROOT_FWD, RP_ROOT_SIDE, RP_ROOT_UP, RP_ROOT_YAW,          // 整個角色的位移（根運動）：前、右、上（身高）、轉向（度）
    RP_HIP_X, RP_HIP_Y, RP_HIP_Z, RP_HIP_YAW, RP_HIP_PITCH, RP_HIP_ROLL,   // 髖：右、上、前（身高）；轉、前傾、側傾（度）
    RP_TWIST, RP_LEAN, RP_SIDE,                                   // 胸相對髖：扭轉、前傾、側彎
    RP_LOOK_YAW, RP_LOOK_PITCH,                                   // 頭看的方向（相對角色正面）
    RP_LEGL_X, RP_LEGL_Y, RP_LEGL_Z, RP_LEGL_YAW, RP_LEGL_PITCH, RP_LEGL_KNEE,   // 腳踝相對站姿的位置（身高）、腳尖轉向、踮腳、膝蓋朝向
    RP_LEGR_X, RP_LEGR_Y, RP_LEGR_Z, RP_LEGR_YAW, RP_LEGR_PITCH, RP_LEGR_KNEE,
    RP_ARML_AZ, RP_ARML_EL, RP_ARML_REACH, RP_ARML_ELBOW, RP_ARML_ROLL,          // 手相對肩膀的方向與伸出比例（0–1）、手肘外翻、手腕轉
    RP_ARMR_AZ, RP_ARMR_EL, RP_ARMR_REACH, RP_ARMR_ELBOW, RP_ARMR_ROLL,
    RP_WEAPON, RP_W_AZ, RP_W_EL, RP_W_ROLL,                       // 右手的東西：0 不管、1 刀身指向 (az,el)、2 槍口指向 (az,el)
    RP_WEAPON2, RP_W2_AZ, RP_W2_EL, RP_W2_ROLL,                   // 左手的東西
    RP_OFFHAND,                                                   // 1＝左手握在右手武器上（雙手武器）；-1＝右手握在左手武器上（拉弓）
    RP_OFF_DIST,                                                  // 另一隻手握在離握點多遠（身高；正值往尖端）
    RP_CAPE,                                                      // 披風往後掀起的角度
    RP_COUNT
};
extern const char* const RIG_FIELD_NAME[RP_COUNT];
int rigFieldByName(const char* name);

struct RigPose {
    f32 v[RP_COUNT];
    RigPose();                       // 自然站姿
    f32& operator[](int i) { return v[i]; }
    f32 operator[](int i) const { return v[i]; }
    void mirror();                   // 左右對調
};
RigPose rigLerp(const RigPose& a, const RigPose& b, f32 t);

// 解出骨頭姿勢。結果是模型空間（不含根運動）。
void rigSolve(const Skeleton& sk, const RigPose& rp, Pose& out);
// 方向 (az, el)（度）→ 單位向量（模型空間，-Z 是前）
Vec3 rigDir(f32 az, f32 el);

}  // namespace mo
