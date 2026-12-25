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
    RigPose out;                      // 最近一次算出來的姿勢

    void play(const Clip* c, f32 fadeSec = 0.12f, f32 startT = 0, f32 spd = 1);
    void playOver(const Clip* c, f32 spd = 1) { over = c; overT = 0; overOn = c != nullptr; overSpeed = spd; }
    void stopOver() { overOn = false; }
    // 往前走 dt 秒。root：這一格的根運動（前、右、上、轉向），以角色目前面向為準，單位是身高與度。
    // fired：這一格經過的事件（可為 null）。
    void update(f32 dt, f32* root = nullptr, std::vector<const ClipEvent*>* fired = nullptr);
    bool done() const { return clip && !clip->loop && t >= clip->duration; }
    f32 phase() const { return clip && clip->duration > 0 ? t / clip->duration : 0; }

   private:
    RigPose from_;
    f32 fade_ = 0, fadeLen_ = 0;
    bool has_ = false;
};

}  // namespace mo
