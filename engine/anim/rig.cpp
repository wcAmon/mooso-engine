#include "rig.h"

#include <string.h>

namespace mo {

const char* const RIG_FIELD_NAME[RP_COUNT] = {
    "rootFwd", "rootSide", "rootUp", "rootYaw",
    "hipX", "hipY", "hipZ", "hipYaw", "hipPitch", "hipRoll",
    "twist", "lean", "side", "lookYaw", "lookPitch",
    "legL.x", "legL.y", "legL.z", "legL.yaw", "legL.pitch", "legL.knee",
    "legR.x", "legR.y", "legR.z", "legR.yaw", "legR.pitch", "legR.knee",
    "armL.az", "armL.el", "armL.reach", "armL.elbow", "armL.roll",
    "armR.az", "armR.el", "armR.reach", "armR.elbow", "armR.roll",
    "weapon", "wAz", "wEl", "wRoll",
    "weapon2", "w2Az", "w2El", "w2Roll",
    "offhand", "offDist", "cape"};
int rigFieldByName(const char* name) {
    for (int i = 0; i < RP_COUNT; i++) if (!strcmp(RIG_FIELD_NAME[i], name)) return i;
    return -1;
}

RigPose::RigPose() {
    for (auto& x : v) x = 0;
    v[RP_LEGL_YAW] = -8; v[RP_LEGR_YAW] = 8;
    v[RP_ARML_AZ] = -14; v[RP_ARML_EL] = -80; v[RP_ARML_REACH] = 0.94f;
    v[RP_ARMR_AZ] = 14; v[RP_ARMR_EL] = -80; v[RP_ARMR_REACH] = 0.94f;
    v[RP_W_EL] = 60; v[RP_W2_EL] = 60;
}
void RigPose::mirror() {
    static const u8 NEG[] = {RP_ROOT_SIDE, RP_ROOT_YAW, RP_HIP_X, RP_HIP_YAW, RP_HIP_ROLL, RP_TWIST, RP_SIDE, RP_LOOK_YAW};
    for (u8 i : NEG) v[i] = -v[i];
    for (int k = 0; k < 6; k++) mswap(v[RP_LEGL_X + k], v[RP_LEGR_X + k]);
    for (int k = 0; k < 5; k++) mswap(v[RP_ARML_AZ + k], v[RP_ARMR_AZ + k]);
    for (int k = 0; k < 4; k++) mswap(v[RP_WEAPON + k], v[RP_WEAPON2 + k]);
    static const u8 NEG2[] = {RP_LEGL_X, RP_LEGR_X, RP_LEGL_YAW, RP_LEGR_YAW, RP_LEGL_KNEE, RP_LEGR_KNEE, RP_ARML_AZ, RP_ARMR_AZ, RP_ARML_ROLL, RP_ARMR_ROLL, RP_W_AZ, RP_W2_AZ, RP_W_ROLL, RP_W2_ROLL};
    for (u8 i : NEG2) v[i] = -v[i];
    v[RP_OFFHAND] = -v[RP_OFFHAND];
}
RigPose rigLerp(const RigPose& a, const RigPose& b, f32 t) {
    RigPose r;
    for (int i = 0; i < RP_COUNT; i++) r.v[i] = a.v[i] + (b.v[i] - a.v[i]) * t;
    r.v[RP_WEAPON] = t < 0.5f ? a.v[RP_WEAPON] : b.v[RP_WEAPON];
    r.v[RP_WEAPON2] = t < 0.5f ? a.v[RP_WEAPON2] : b.v[RP_WEAPON2];
    return r;
}

Vec3 rigDir(f32 az, f32 el) {
    f32 a = az * DEG, e = el * DEG, ce = mcos(e);
    return {msin(a) * ce, msin(e), -mcos(a) * ce};
}

namespace {
Quat yawQ(f32 deg) { return qy(-deg * DEG); }       // 正值往右轉
Quat pitchQ(f32 deg) { return qx(deg * DEG); }      // 正值往上
Quat rollQ(f32 deg) { return qz(-deg * DEG); }      // 正值往右倒
// 兩段骨的 IK：回傳中間關節的位置
Vec3 twoBone(Vec3 a, Vec3& target, f32 l1, f32 l2, Vec3 pole) {
    Vec3 d = target - a;
    f32 dist = len(d), mx = (l1 + l2) * 0.9995f, mn = mabs(l1 - l2) + 0.01f;
    Vec3 dir = dist > 1e-5f ? d * (1 / dist) : Vec3(0, -1, 0);
    if (dist > mx) { dist = mx; target = a + dir * dist; }
    if (dist < mn) { dist = mn; target = a + dir * dist; }
    f32 x = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist);
    f32 h = msqrt(mmax(l1 * l1 - x * x, 0.0f));
    Vec3 pp = pole - dir * dot(pole, dir);
    if (len2(pp) < 1e-8f) pp = perp(dir);
    return a + dir * x + norm(pp) * h;
}
// 把（綁定方向、綁定轉軸）這組座標轉到（新方向、新轉軸）
Quat frameTo(Vec3 d0, Vec3 h0, Vec3 d1, Vec3 h1) {
    h0 = norm(h0 - d0 * dot(h0, d0));
    h1 = h1 - d1 * dot(h1, d1);
    if (len2(h1) < 1e-8f) h1 = perp(d1);
    h1 = norm(h1);
    Quat a = qbasis(d0, h0, cross(d0, h0)), b = qbasis(d1, h1, cross(d1, h1));
    return norm(b * conj(a));
}
}  // namespace

void rigSolve(const Skeleton& sk, const RigPose& rp, Pose& out) {
    const f32 H = sk.height;
    const Vec3* R = sk.rest;
    Quat* q = out.rot;
    for (int i = 0; i < B_COUNT; i++) q[i] = Quat();
    // 髖
    out.hips = R[B_HIPS] + Vec3(rp[RP_HIP_X] * H, rp[RP_HIP_Y] * H, -rp[RP_HIP_Z] * H);
    Quat hipsQ = norm(yawQ(rp[RP_HIP_YAW]) * pitchQ(-rp[RP_HIP_PITCH]) * rollQ(rp[RP_HIP_ROLL]));
    q[B_HIPS] = hipsQ;
    // 脊椎：扭轉與前傾分給兩節
    Quat spineQ = norm(hipsQ * yawQ(rp[RP_TWIST] * 0.3f) * pitchQ(-rp[RP_LEAN] * 0.33f) * rollQ(rp[RP_SIDE] * 0.33f));
    Quat spine2Q = norm(hipsQ * yawQ(rp[RP_TWIST] * 0.65f) * pitchQ(-rp[RP_LEAN] * 0.68f) * rollQ(rp[RP_SIDE] * 0.68f));
    Quat chestQ = norm(hipsQ * yawQ(rp[RP_TWIST]) * pitchQ(-rp[RP_LEAN]) * rollQ(rp[RP_SIDE]));
    q[B_SPINE] = spineQ;
    q[B_SPINE2] = spine2Q;
    q[B_CHEST] = chestQ;
    Quat lookQ = norm(yawQ(rp[RP_LOOK_YAW]) * pitchQ(rp[RP_LOOK_PITCH]));
    q[B_HEAD] = slerp(chestQ, lookQ, 0.8f);
    q[B_NECK] = slerp(chestQ, q[B_HEAD], 0.5f);
    q[B_CLAV_L] = q[B_CLAV_R] = chestQ;
    q[B_BACK] = norm(chestQ * pitchQ(-rp[RP_CAPE]));      // 披風掛在背後往下垂：繞 X 軸轉負的角度，下襬才是往後、往上掀（正的會轉進身體裡）
    for (int b = B_AUX0; b < B_COUNT; b++) q[b] = sk.parent[b] >= 0 ? q[sk.parent[b]] : chestQ;      // 附屬骨頭先跟著父骨頭；會擺動的由執行期另外算
    Vec3 spineJ = out.hips + rot(hipsQ, R[B_SPINE] - R[B_HIPS]);
    Vec3 spine2J = spineJ + rot(spineQ, R[B_SPINE2] - R[B_SPINE]);
    Vec3 chestJ = spine2J + rot(spine2Q, R[B_CHEST] - R[B_SPINE2]);

    // 手臂
    const f32 armLen = sk.upperArm + sk.foreArm;
    Vec3 grip[2], wdir[2];
    bool gripSet[2] = {false, false};
    Quat handQ[2];
    bool handSet[2] = {false, false};
    Vec3 shoulder[2];
    for (int s = 0; s < 2; s++) shoulder[s] = chestJ + rot(chestQ, R[s ? B_UARM_R : B_UARM_L] - R[B_CHEST]);
    auto armTarget = [&](int s) {
        const f32* a = &rp.v[s ? RP_ARMR_AZ : RP_ARML_AZ];
        return shoulder[s] + rot(chestQ, rigDir(a[0], a[1])) * (msat(a[2]) * armLen);
    };
    // 手上的東西決定手的旋轉
    auto holdQ = [&](int s, int mode, f32 az, f32 el, f32 roll, Vec3 gripPos, Vec3& dirOut) {
        int pb = s ? B_PROP_R : B_PROP_L;
        Vec3 D = rot(chestQ, rigDir(az, el));
        dirOut = D;
        Vec3 f = norm(gripPos - shoulder[s]);
        Vec3 X, Y, Z;
        if (mode == 2) {          // 槍：-Z 指向目標，+Y 朝上
            Z = -D;
            Vec3 up = rot(chestQ, Vec3(0, 1, 0));
            Y = up - Z * dot(up, Z);
            if (len2(Y) < 1e-4f) Y = perp(Z);
            Y = norm(Y);
        } else {                  // 刀：+Y 指向目標，-Z 盡量順著手臂
            Y = D;
            Vec3 z = -(f - Y * dot(f, Y));
            if (len2(z) < 0.02f) { Vec3 up = rot(chestQ, Vec3(0, s ? 0.3f : -0.3f, 1)); z = up - Y * dot(up, Y); }
            Z = norm(z);
        }
        if (roll != 0) { Quat rq = qaxis(mode == 2 ? -Z : Y, -roll * DEG); Y = rot(rq, Y); Z = rot(rq, Z); }
        X = cross(Y, Z);
        return norm(qbasis(X, Y, Z) * conj(sk.restRot[pb]));
    };
    int mode[2] = {(int)(rp[RP_WEAPON2] + 0.5f), (int)(rp[RP_WEAPON] + 0.5f)};
    for (int s = 0; s < 2; s++) {
        if (!mode[s]) continue;
        const f32* w = &rp.v[s ? RP_W_AZ : RP_W2_AZ];
        grip[s] = armTarget(s);
        handQ[s] = holdQ(s, mode[s], w[0], w[1], w[2], grip[s], wdir[s]);
        gripSet[s] = handSet[s] = true;
    }
    // 另一隻手握到武器上
    int off = rp[RP_OFFHAND] > 0.5f ? 0 : rp[RP_OFFHAND] < -0.5f ? 1 : -1;   // 哪一隻手去握
    if (off >= 0 && gripSet[1 - off]) {
        int main = 1 - off;
        Vec3 along = wdir[main];
        if (rp[RP_OFFHAND] < 0) along = rot(handQ[main], rot(sk.restRot[main ? B_PROP_R : B_PROP_L], Vec3(0, 0, 1)));   // 拉弓：往身體這邊拉
        int pb = off ? B_PROP_R : B_PROP_L, oh = off ? B_HAND_R : B_HAND_L;
        auto place = [&](f32 dist) {
            grip[off] = grip[main] + along * dist;
            Vec3 f = norm(grip[off] - shoulder[off]);
            Vec3 Y = mode[main] == 2 ? rot(handQ[main], rot(sk.restRot[main ? B_PROP_R : B_PROP_L], Vec3(0, 1, 0))) : wdir[main];
            if (rp[RP_OFFHAND] < 0) { Y = rot(chestQ, Vec3(0, 1, 0)); }          // 拉弓：手只是捏著弦
            Vec3 z = -(f - Y * dot(f, Y));
            if (len2(z) < 0.02f) { Vec3 up = rot(chestQ, Vec3(0, 0, 1)); z = up - Y * dot(up, Y); }
            Vec3 Z = norm(z), X = cross(Y, Z);
            handQ[off] = norm(qbasis(X, Y, Z) * conj(sk.restRot[pb]));
        };
        f32 nominal = rp[RP_OFF_DIST] * H;
        place(nominal);
        if (rp[RP_OFFHAND] > 0) {                   // 長柄：搆不到就滑把
            f32 sl = offhandSlide(grip[main] - rot(handQ[off], sk.grip[off] - R[oh]) - shoulder[off], along, nominal, armLen * 0.97f, sk.scale);
            if (sl != nominal) place(sl);
        }
        gripSet[off] = handSet[off] = true;
    }
    for (int s = 0; s < 2; s++) {
        int ua = s ? B_UARM_R : B_UARM_L, fa = s ? B_FARM_R : B_FARM_L, ha = s ? B_HAND_R : B_HAND_L, pb = s ? B_PROP_R : B_PROP_L;
        const f32* a = &rp.v[s ? RP_ARMR_AZ : RP_ARML_AZ];
        Vec3 wrist = gripSet[s] ? grip[s] - rot(handQ[s], sk.grip[s] - R[ha]) : armTarget(s);
        f32 sx = s ? 1.0f : -1.0f;
        Vec3 pole0 = rot(chestQ, norm(Vec3(sx * 0.45f, -0.75f, 0.5f)));
        Vec3 axis = norm(wrist - shoulder[s]);
        Vec3 pole = rot(qaxis(axis, a[3] * DEG * sx), pole0);
        Vec3 target = wrist;
        // 鎖骨跟著手臂抬高一點；肩關節的位置要用轉過的鎖骨算，手才會準確落在目標上
        int cl = s ? B_CLAV_R : B_CLAV_L;
        f32 lift = msat(axis.y * 0.5f + 0.1f);
        q[cl] = norm(chestQ * qz(sx * lift * 0.35f));
        Vec3 sh = chestJ + rot(chestQ, R[cl] - R[B_CHEST]) + rot(q[cl], R[ua] - R[cl]);
        Vec3 elbow = twoBone(sh, target, sk.upperArm, sk.foreArm, pole);
        Vec3 d1 = norm(elbow - sh), d2 = norm(target - elbow);
        Vec3 n = cross(d1, d2);
        if (len2(n) < 1e-6f) n = cross(d1, pole);
        n = norm(n);
        q[ua] = frameTo(sk.armDir[s], sk.armHinge[s], d1, n);
        q[fa] = frameTo(sk.armDir[s], sk.armHinge[s], d2, n);
        q[ha] = handSet[s] ? handQ[s] : norm(qaxis(d2, a[4] * DEG * sx) * q[fa]);
        q[pb] = q[ha];
    }
    // 腿
    for (int s = 0; s < 2; s++) {
        int th = s ? B_THIGH_R : B_THIGH_L, sn = s ? B_SHIN_R : B_SHIN_L, ft = s ? B_FOOT_R : B_FOOT_L, to = s ? B_TOE_R : B_TOE_L;
        const f32* l = &rp.v[s ? RP_LEGR_X : RP_LEGL_X];
        Vec3 hipJ = out.hips + rot(hipsQ, R[th] - R[B_HIPS]);
        Vec3 ankle = Vec3(R[ft].x + l[0] * H, R[ft].y + l[1] * H, R[ft].z - l[2] * H);
        Quat footQ = norm(yawQ(l[3]) * pitchQ(-l[4]));
        f32 kneeYaw = l[3] * 0.6f + rp[RP_HIP_YAW] * 0.4f + l[5];
        Vec3 pole = rot(yawQ(kneeYaw), Vec3(0, 0.15f, -1));
        Vec3 knee = twoBone(hipJ, ankle, sk.thigh, sk.shin, pole);
        Vec3 d1 = norm(knee - hipJ), d2 = norm(ankle - knee);
        Vec3 n = cross(d1, d2);
        if (len2(n) < 1e-6f) n = cross(d1, pole) * -1.0f;
        n = norm(n);
        q[th] = frameTo(sk.legDir[s][0], Vec3(-1, 0, 0), d1, n);
        q[sn] = frameTo(sk.legDir[s][1], Vec3(-1, 0, 0), d2, n);
        q[ft] = footQ;
        q[to] = norm(yawQ(l[3]) * pitchQ(mmin(-l[4] * 0.3f, 0.0f)));
    }
    poseTwist(sk, out);
}

}  // namespace mo
