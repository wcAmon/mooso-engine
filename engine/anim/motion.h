// 動作合成：把「動作規格」（JSON）烘成一段動作（Clip）。動作不是錄的，是算的：
//   keys  關鍵姿勢內插（攻擊、受擊、跳躍…），腳會自己踩穩、需要時自己跨步
//   gait  走路／跑步的循環（給速度、步頻、方向就能生成）
//   idle  站著呼吸的循環
// 一段動作存的是每格的 RigPose（不是骨頭旋轉），混合時直接混 RigPose 再解一次姿勢，
// 所以混合的過程中腳還是踩在地上、手還是握著武器。
#pragma once
#include <string>
#include <vector>

#include "../core/json.h"
#include "rig.h"

namespace mo {

struct ClipEvent {
    f32 t = 0;
    u32 kind = 0;            // hashStr(名字)
    std::string name;
    f32 v[4] = {0, 0, 0, 0};
};

struct Clip {
    std::string name;
    f32 fps = 30, duration = 0;
    bool loop = false;
    std::vector<RigPose> frames;      // 根運動欄位（rootFwd…）是從這段動作開頭算起的累計值
    std::vector<ClipEvent> events;
    RigPose at(f32 t) const;                                   // t 秒的姿勢（循環動作會繞回去）
    void rootAt(f32 t, f32* fwdSideUpYaw) const;               // t 秒的累計根運動（循環動作可以超過一圈）
    f32 cycleFwd() const { return frames.empty() ? 0 : frames.back()[RP_ROOT_FWD] - frames[0][RP_ROOT_FWD]; }
};

struct MotionSet {
    std::vector<Clip> clips;
    const Clip* find(const std::string& name) const;
    int index(const std::string& name) const;
};

// 內建的基本姿勢（stand、sword、spear、greatsword、dual、bow、bow_draw、shield、rifle、rifle_aim、pistol、guard…）
bool namedPose(const std::string& name, RigPose& out);
std::vector<std::string> namedPoses();

// 烘一段動作。poses：這份規格自己定義的姿勢（可為 null）。
bool bakeClip(const Json& spec, const Json* poses, Clip& out, std::string* err = nullptr);
// 烘一整份：{ "poses": {名字: {...}}, "clips": [ {...}, ... ] }
bool bakeMotionSet(const Json& spec, MotionSet& out, std::string* err = nullptr);
// 內建動作庫的規格文字（JSON）。style：sword、spear、greatsword、dual、bow、shield、rifle、pistol、unarmed
std::string builtinMotions(const std::string& style);
std::vector<std::string> motionStyles();

}  // namespace mo
