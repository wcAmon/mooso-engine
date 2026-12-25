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

// 鍛造出來的一格骨頭姿勢（mooso forge 用 Kimodo 生成，見 anim/kimodo.h）。和身材無關：
// 旋轉是「從綁定姿勢轉了多少」的模型空間旋轉，髖的位移以腿長為單位，所以同一份資料可以套在不同體型的人物上。
struct PoseKey {
    Vec3 hips;                        // 髖相對綁定位置的位移 ÷ 腿長
    Quat rot[B_BODY];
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

    // ── 鍛造（可有可無）：程序化的 frames 是編排（時間、根運動、事件、武器的路線），baked 是 Kimodo 補上的全身動作
    std::string kind;                 // keys／strokes／gait／idle
    std::string hint;                 // 自動寫出來的英文動作描述（不含主詞），給 Kimodo 當提示
    Json kimodo;                      // 規格裡的 "kimodo" 欄位：false＝這段不鍛造；{prompt, seeds, stretch, …}＝改設定
    u64 hash = 0;                     // 規格的雜湊：鍛造資料是不是照現在這份規格做的
    std::vector<PoseKey> baked;       // 和 frames 一格對一格；空的＝只有程序化動作
    bool forged() const { return !baked.empty(); }
    // t 秒的骨頭姿勢（要有 baked）。披風、道具、附屬骨頭照程序化那一格補上。
    void poseAt(const Skeleton& sk, f32 t, Pose& out) const;
};
// 骨頭姿勢軌 ↔ 位元組（每格 138 位元組：髖 3×16 位元、22 根骨頭各 48 位元的四元數；前臂扭轉骨不存，用的時候再算）
void packPoseKeys(const std::vector<PoseKey>& keys, std::vector<u8>& out);
bool unpackPoseKeys(const u8* data, size_t size, size_t frames, std::vector<PoseKey>& out);
// 另一隻手握回武器上（雙手武器、拉弓）：照 rp 的 offhand／offDist，把那隻手的手腕移到武器上該握的位置
void poseOffhand(const Skeleton& sk, const RigPose& rp, Pose& pose);
// 同上，只算位置不動姿勢：回傳是哪一隻手（0 左、1 右；沒有就 -1），wrist 是它的手腕該在的位置
int offhandWrist(const Skeleton& sk, const RigPose& rp, const Pose& pose, Vec3& wrist);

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
