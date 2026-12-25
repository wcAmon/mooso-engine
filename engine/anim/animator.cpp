#include "animator.h"

namespace mo {

void Animator::play(const Clip* c, f32 fadeSec, f32 startT, f32 spd) {
    if (has_ && fadeSec > 0) {
        from_ = out; fade_ = fadeLen_ = fadeSec;
        fromBone_ = lastOk_ && (lastBone_ || (c && c->forged()));       // 任何一邊有鍛造過的動作，就在骨頭空間淡入
        if (fromBone_) fromPose_ = last_;
    } else { fade_ = 0; fromBone_ = false; }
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
    const bool bone = clip->forged() || (fade_ > 0 && fromBone_);     // 這一格要不要在骨頭空間算
    RigPose raw = p;
    if (fade_ > 0) {
        fade_ = mmax(fade_ - dt, 0.0f);
        f32 u = 1 - fade_ / fadeLen_; u = u * u * (3 - 2 * u);
        RigPose q = rigLerp(from_, p, u);
        for (int k = 0; k < 4; k++) q[k] = p[k];
        p = q;
    }
    // 上半身那一層
    overW = mclamp(overW + (overOn ? dt : -dt) / 0.1f, 0.0f, 1.0f);
    RigPose o;
    f32 w = 0;
    if (over && overW > 0) {
        overT += dt * overSpeed;
        if (!over->loop && overT >= over->duration) { overT = over->duration; overOn = false; }
        o = over->at(overT);
        w = overW * overW * (3 - 2 * overW);
        if (fired && overOn) for (auto& e : over->events) if (e.t > overT - dt * overSpeed && e.t <= overT) fired->push_back(&e);
    } else if (!overOn) over = nullptr;
    auto layer = [&](RigPose& q) {
        if (w > 0) {
            for (int f = RP_TWIST; f <= RP_LOOK_PITCH; f++) q[f] += (o[f] - q[f]) * w;
            for (int f = RP_ARML_AZ; f <= RP_OFF_DIST; f++) q[f] += (o[f] - q[f]) * w;
            if (w > 0.5f) { q[RP_WEAPON] = o[RP_WEAPON]; q[RP_WEAPON2] = o[RP_WEAPON2]; q[RP_OFFHAND] = o[RP_OFFHAND]; }
        }
        if (aimPitch != 0 || aimYaw != 0) {
            q[RP_W_EL] += aimPitch; q[RP_ARMR_EL] += aimPitch * 0.85f; q[RP_LOOK_PITCH] += aimPitch * 0.7f; q[RP_LEAN] -= aimPitch * 0.22f;
            q[RP_W2_EL] += aimPitch * (q[RP_WEAPON2] != 0 ? 1.0f : 0.0f); q[RP_ARML_EL] += aimPitch * (q[RP_WEAPON2] != 0 ? 0.85f : 0.0f);
            q[RP_TWIST] += aimYaw * 0.7f; q[RP_LOOK_YAW] += aimYaw;
        }
        q[RP_HIP_ROLL] += turnLean; q[RP_SIDE] += turnLean * 0.6f;
    };
    layer(p);
    out = p;
    if (bone) { layer(raw); cur_ = raw; }
    upper_ = mmax(w, (aimPitch != 0 || aimYaw != 0) ? 1.0f : 0.0f);
    has_ = true;
}

void Animator::solve(const Skeleton& sk, Pose& pose) {
    const bool fading = fade_ > 0 && fadeLen_ > 0;
    const bool bone = clip && (clip->forged() || (fading && fromBone_));
    if (!bone) {                                   // 純程序化：和以前完全一樣
        rigSolve(sk, out, pose);
        last_ = pose; lastOk_ = true; lastBone_ = false;
        return;
    }
    Pose cur;
    if (clip->forged()) {
        clip->poseAt(sk, t, cur);
        if (upper_ > 0) {                          // 上半身疊層、瞄準：腰以上用程序化的
            Pose pr;
            rigSolve(sk, cur_, pr);
            static const u8 UP[] = {B_SPINE, B_SPINE2, B_CHEST, B_NECK, B_HEAD, B_CLAV_L, B_UARM_L, B_FARM_L, B_TWIST_L, B_HAND_L, B_CLAV_R, B_UARM_R, B_FARM_R, B_TWIST_R, B_HAND_R, B_PROP_R, B_PROP_L, B_BACK};
            for (u8 b : UP) cur.rot[b] = nlerp(cur.rot[b], pr.rot[b], upper_);
            for (int b = B_AUX0; b < B_COUNT; b++) cur.rot[b] = sk.parent[b] >= 0 ? cur.rot[sk.parent[b]] : cur.rot[B_CHEST];
        }
    } else rigSolve(sk, cur_, cur);
    if (fading && fromBone_) {
        f32 u = 1 - fade_ / fadeLen_; u = u * u * (3 - 2 * u);
        poseLerp(fromPose_, cur, u, pose);
    } else pose = cur;
    poseOffhand(sk, cur_, pose);                   // 混合過的姿勢，兩隻手不一定還在同一把武器上：重新握好
    last_ = pose; lastOk_ = true; lastBone_ = true;
}

}  // namespace mo
