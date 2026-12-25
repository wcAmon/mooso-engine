// 播放動作：一個角色一個 Animator。換動作時從目前的姿勢淡過去；可以再疊一層只管上半身的動作
// （邊跑邊開槍、邊走邊拉弓）；瞄準的俯仰是直接改姿勢的數字，不需要另外的動作。
#pragma once
#include "motion.h"

namespace mo {

struct Animator {
    const Clip* clip = nullptr;
    f32 t = 0, speed = 1;
    const Clip* over = nullptr;       // 上半身那一層
    f32 overT = 0, overW = 0, overSpeed = 1;
    bool overOn = false;
    f32 aimPitch = 0, aimYaw = 0;     // 度；瞄準時把武器、手臂、視線一起抬高或壓低
    f32 turnLean = 0;                 // 轉彎時身體往內傾（度）
    RigPose out;                      // 最近一次算出來的姿勢（程序化的那一份）

    void play(const Clip* c, f32 fadeSec = 0.12f, f32 startT = 0, f32 spd = 1);
    // 解出這一格的骨頭姿勢（update 之後呼叫）。
    // 兩邊都是程序化動作：和以前一樣，在 RigPose 空間混合再解一次（腳踩得住、手握得住）。
    // 有鍛造過的動作（Clip::baked）：直接用烘好的骨頭姿勢，換動作時在骨頭空間淡入；
    // 上半身疊層與瞄準還是用程序化的上半身，另一隻手每一格重新握回武器上。
    void solve(const Skeleton& sk, Pose& pose);
    void playOver(const Clip* c, f32 spd = 1) { over = c; overT = 0; overOn = c != nullptr; overSpeed = spd; }
    void stopOver() { overOn = false; }
    // 往前走 dt 秒。root：這一格的根運動（前、右、上、轉向），以角色目前面向為準，單位是身高與度。
    // fired：這一格經過的事件（可為 null）。
    void update(f32 dt, f32* root = nullptr, std::vector<const ClipEvent*>* fired = nullptr);
    bool done() const { return clip && !clip->loop && t >= clip->duration; }
    f32 phase() const { return clip && clip->duration > 0 ? t / clip->duration : 0; }

   private:
    RigPose from_;
    RigPose cur_;                     // 這一格「不含淡入」的姿勢（骨頭空間混合時用）
    f32 fade_ = 0, fadeLen_ = 0;
    bool has_ = false;
    Pose last_, fromPose_;            // 上一次解出來的骨頭姿勢；開始淡入時的骨頭姿勢
    bool lastOk_ = false, lastBone_ = false, fromBone_ = false;
    f32 upper_ = 0;                   // 上半身有多少要用程序化的（疊層、瞄準）
};

}  // namespace mo
