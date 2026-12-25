#include "animator.h"

namespace mo {

void Animator::play(const Clip* c, f32 fadeSec, f32 startT, f32 spd) {
    if (has_ && fadeSec > 0) { from_ = out; fade_ = fadeLen_ = fadeSec; } else fade_ = 0;
    clip = c; t = startT; speed = spd;
}

void Animator::update(f32 dt, f32* root, std::vector<const ClipEvent*>* fired) {
    if (root) root[0] = root[1] = root[2] = root[3] = 0;
    if (!clip) { has_ = true; return; }
    f32 t0 = t, t1 = t + dt * speed;
    if (!clip->loop && t1 > clip->duration) t1 = clip->duration;
    if (root && t1 != t0) {
        f32 a[4], b[4];
        clip->rootAt(t0, a); clip->rootAt(t1, b);
        f32 yaw = a[3] * DEG, c = mcos(yaw), s = msin(yaw), dz = b[0] - a[0], dx = b[1] - a[1];
        root[0] = dz * c + dx * s;      // 轉到角色目前的面向
        root[1] = dx * c - dz * s;
        root[2] = b[2] - a[2];
        root[3] = b[3] - a[3];
    }
    if (fired) {
        for (auto& e : clip->events) {
            if (clip->loop && clip->duration > 0) {
                f32 lap0 = mfloor(t0 / clip->duration), lap1 = mfloor(t1 / clip->duration);
                f32 et = e.t + lap0 * clip->duration;
                if ((et > t0 && et <= t1) || (lap1 > lap0 && e.t + lap1 * clip->duration <= t1)) fired->push_back(&e);
            } else if ((e.t > t0 || (t0 == 0 && e.t == 0)) && e.t <= t1 && t1 != t0) fired->push_back(&e);
        }
    }
    t = t1;
    RigPose p = clip->at(t);
    if (fade_ > 0) {
        fade_ = mmax(fade_ - dt, 0.0f);
        f32 u = 1 - fade_ / fadeLen_; u = u * u * (3 - 2 * u);
        RigPose q = rigLerp(from_, p, u);
        for (int k = 0; k < 4; k++) q[k] = p[k];
        p = q;
    }
    // 上半身那一層
    overW = mclamp(overW + (overOn ? dt : -dt) / 0.1f, 0.0f, 1.0f);
    if (over && overW > 0) {
        overT += dt * overSpeed;
        if (!over->loop && overT >= over->duration) { overT = over->duration; overOn = false; }
        RigPose o = over->at(overT);
        f32 w = overW * overW * (3 - 2 * overW);
        for (int f = RP_TWIST; f <= RP_LOOK_PITCH; f++) p[f] += (o[f] - p[f]) * w;
        for (int f = RP_ARML_AZ; f <= RP_OFF_DIST; f++) p[f] += (o[f] - p[f]) * w;
        if (w > 0.5f) { p[RP_WEAPON] = o[RP_WEAPON]; p[RP_WEAPON2] = o[RP_WEAPON2]; p[RP_OFFHAND] = o[RP_OFFHAND]; }
        if (fired && overOn) for (auto& e : over->events) if (e.t > overT - dt * overSpeed && e.t <= overT) fired->push_back(&e);
    } else if (!overOn) over = nullptr;
    if (aimPitch != 0 || aimYaw != 0) {
        p[RP_W_EL] += aimPitch; p[RP_ARMR_EL] += aimPitch * 0.85f; p[RP_LOOK_PITCH] += aimPitch * 0.7f; p[RP_LEAN] -= aimPitch * 0.22f;
        p[RP_W2_EL] += aimPitch * (p[RP_WEAPON2] != 0 ? 1.0f : 0.0f); p[RP_ARML_EL] += aimPitch * (p[RP_WEAPON2] != 0 ? 0.85f : 0.0f);
        p[RP_TWIST] += aimYaw * 0.7f; p[RP_LOOK_YAW] += aimYaw;
    }
    p[RP_HIP_ROLL] += turnLean; p[RP_SIDE] += turnLean * 0.6f;
    out = p;
    has_ = true;
}

}  // namespace mo
