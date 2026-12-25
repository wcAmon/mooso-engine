#include "motion.h"

#include <stdlib.h>
#include <string.h>

namespace mo {

// 動作烘焙的版本：改了程序化動作的算法（同一份規格烘出不同的結果）就加一，舊的鍛造資料會被認出來是過期的
static const u64 MOTION_VERSION = 0x6d6f6f736f0001ULL;

// ---------- Clip ----------
RigPose Clip::at(f32 t) const {
    if (frames.empty()) return RigPose();
    int n = (int)frames.size();
    if (n == 1) return frames[0];
    f32 f = t * fps;
    f32 span = (f32)(n - 1);
    f32 laps = 0;
    if (loop) { laps = mfloor(f / span); f -= laps * span; }
    f = mclamp(f, 0.0f, span);
    int i = mmin((int)f, n - 2);
    RigPose r = rigLerp(frames[i], frames[i + 1], f - i);
    if (loop && laps != 0) for (int k = RP_ROOT_FWD; k <= RP_ROOT_YAW; k++) r[k] += laps * (frames[n - 1][k] - frames[0][k]);
    return r;
}
void Clip::rootAt(f32 t, f32* o) const {
    RigPose r = at(t);
    o[0] = r[RP_ROOT_FWD]; o[1] = r[RP_ROOT_SIDE]; o[2] = r[RP_ROOT_UP]; o[3] = r[RP_ROOT_YAW];
}
const Clip* MotionSet::find(const std::string& name) const { int i = index(name); return i < 0 ? nullptr : &clips[i]; }
int MotionSet::index(const std::string& name) const {
    for (size_t i = 0; i < clips.size(); i++) if (clips[i].name == name) return (int)i;
    return -1;
}

// ---------- 內建姿勢 ----------
namespace {
struct Named { const char* name; const char* base; const char* set; };
// 寫法和 JSON 規格裡的 "set" 一樣，只是用「欄位=值」的字串，省得在 C++ 裡寫一堆大括號
const char* const FIGHT_LEGS = "legL.z=0.10 legL.x=-0.02 legL.yaw=-8 legR.z=-0.10 legR.x=0.035 legR.yaw=38 hipY=-0.035 hipYaw=22 twist=-12";
const Named NAMED[] = {
    {"stand", nullptr, ""},
    {"ready", nullptr, "legL.z=0.10 legL.x=-0.02 legL.yaw=-8 legR.z=-0.10 legR.x=0.035 legR.yaw=38 hipY=-0.035 hipYaw=22 twist=-12 armL.az=-30 armL.el=-35 armL.reach=0.5 armR.az=30 armR.el=-40 armR.reach=0.5"},
    {"sword", "ready", "weapon=1 armR.az=32 armR.el=-38 armR.reach=0.55 wAz=-18 wEl=52 armL.az=-38 armL.el=-48 armL.reach=0.5"},
    {"spear", "ready", "weapon=1 armR.az=52 armR.el=-58 armR.reach=0.62 wAz=-14 wEl=10 offhand=1 offDist=0.30"},
    {"greatsword", "ready", "weapon=1 armR.az=22 armR.el=-52 armR.reach=0.6 wAz=-12 wEl=56 offhand=1 offDist=-0.085"},
    {"dual", "ready", "weapon=1 weapon2=1 armR.az=36 armR.el=-30 armR.reach=0.56 wAz=-10 wEl=38 armL.az=-36 armL.el=-34 armL.reach=0.5 w2Az=10 w2El=38 hipY=-0.06"},
    {"bow", "stand", "weapon2=1 armL.az=-30 armL.el=-48 armL.reach=0.72 w2Az=10 w2El=72 armR.az=18 armR.el=-72 armR.reach=0.9 legL.z=0.06 legR.z=-0.05 legR.yaw=25"},
    {"bow_draw", "stand", "weapon2=1 hipYaw=62 twist=18 lookYaw=0 armL.az=-78 armL.el=4 armL.reach=0.98 w2Az=-170 w2El=84 offhand=-1 offDist=0.40 legL.z=0.16 legL.yaw=-20 legR.z=-0.16 legR.yaw=70 legR.x=0.03 hipY=-0.02"},
    {"shield", "ready", "weapon=1 armR.az=40 armR.el=-42 armR.reach=0.55 wAz=0 wEl=48 armL.az=-22 armL.el=-22 armL.reach=0.46 armL.elbow=35"},
    {"guard", "ready", "weapon=1 armR.az=8 armR.el=-12 armR.reach=0.5 wAz=-55 wEl=62 armL.az=-20 armL.el=-20 armL.reach=0.45 hipY=-0.06 lean=6"},
    {"rifle", "ready", "weapon=2 armR.az=26 armR.el=-42 armR.reach=0.42 wAz=-28 wEl=-22 offhand=1 offDist=0.20 hipYaw=28 twist=-16"},
    {"rifle_aim", "ready", "weapon=2 armR.az=22 armR.el=-14 armR.reach=0.36 wAz=0 wEl=0 offhand=1 offDist=0.20 hipYaw=30 twist=-24 lean=6 hipY=-0.045"},
    {"pistol", "ready", "weapon=2 armR.az=10 armR.el=-34 armR.reach=0.5 wAz=-8 wEl=-28 offhand=1 offDist=0.02"},
    {"pistol_aim", "ready", "weapon=2 armR.az=6 armR.el=-6 armR.reach=0.86 wAz=0 wEl=0 offhand=1 offDist=0.02 lean=5"},
    {"crouch", "ready", "hipY=-0.2 lean=22 legL.z=0.14 legR.z=-0.12 legR.pitch=30"},
    {"down", "stand", "hipY=-0.47 hipPitch=-84 hipZ=-0.3 lookPitch=70 legL.z=0.2 legL.y=0.0 legL.pitch=-20 legL.x=-0.04 legR.z=0.18 legR.x=0.05 legR.pitch=-20 armL.az=-70 armL.el=-40 armL.reach=0.9 armR.az=70 armR.el=-40 armR.reach=0.9"},
};
void applySet(RigPose& p, const char* spec) {
    char buf[1024];
    strncpy(buf, spec, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    char* save = nullptr;
    for (char* tok = strtok_r(buf, " ", &save); tok; tok = strtok_r(nullptr, " ", &save)) {
        char* eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        int f = rigFieldByName(tok);
        if (f >= 0) p[f] = (f32)atof(eq + 1);
    }
}
}  // namespace

bool namedPose(const std::string& name, RigPose& out) {
    for (auto& n : NAMED) if (name == n.name) {
        RigPose p;
        if (n.base) namedPose(n.base, p);
        applySet(p, n.set);
        out = p;
        return true;
    }
    return false;
}
std::vector<std::string> namedPoses() {
    std::vector<std::string> r;
    for (auto& n : NAMED) r.push_back(n.name);
    return r;
}

namespace {
bool setFields(RigPose& p, const Json& set, std::string* err) {
    for (size_t i = 0; i < set.k.size(); i++) {
        int f = rigFieldByName(set.k[i].c_str());
        if (f < 0) { if (err) *err = "不認得的姿勢欄位：" + set.k[i]; return false; }
        p[f] = set.a[i].f();
    }
    return true;
}
// 解析一個姿勢：名字，或 {"base": 名字, "set": {...}}，或直接是欄位表
bool resolvePose(const Json& j, const Json* poses, RigPose& p, std::string* err, int depth = 0) {
    if (depth > 8) { if (err) *err = "姿勢互相引用太多層"; return false; }
    if (j.isStr()) {
        if (poses && poses->has(j.s.c_str())) return resolvePose((*poses)[j.s.c_str()], poses, p, err, depth + 1);
        if (namedPose(j.s, p)) return true;
        if (err) *err = "沒有這個姿勢：" + j.s;
        return false;
    }
    if (j.isObj()) {
        if (j.has("base") || j.has("set")) {
            if (j.has("base") && !resolvePose(j["base"], poses, p, err, depth + 1)) return false;
            if (j.has("mirror") && j["mirror"].boolean()) p.mirror();
            return j.has("set") ? setFields(p, j["set"], err) : true;
        }
        return setFields(p, j, err);
    }
    if (err) *err = "姿勢要寫成名字或物件";
    return false;
}

// 非等距 Catmull-Rom：stop 的關鍵格速度是 0
struct Key { f32 t; RigPose p; bool stop; };
RigPose sampleKeys(const std::vector<Key>& K, f32 t, bool loop, f32 dur) {
    int n = (int)K.size();
    if (n == 1) return K[0].p;
    int i = 0;
    while (i < n - 2 && t >= K[i + 1].t) i++;
    const Key& a = K[i]; const Key& b = K[i + 1];
    f32 span = mmax(b.t - a.t, 1e-5f), u = mclamp((t - a.t) / span, 0.0f, 1.0f);
    auto tangent = [&](int idx, int f) {
        const Key& k = K[idx];
        if (k.stop) return 0.0f;
        int ip = idx - 1, in = idx + 1;
        f32 tp, tn, vp, vn;
        if (ip < 0) { if (!loop) return 0.0f; ip = n - 2; tp = K[ip].t - dur; } else tp = K[ip].t;
        if (in >= n) { if (!loop) return 0.0f; in = 1; tn = K[in].t + dur; } else tn = K[in].t;
        vp = K[ip].p[f]; vn = K[in].p[f];
        // 往同一個方向走才給速度，否則當成轉折點（避免衝過頭）
        f32 d0 = k.p[f] - vp, d1 = vn - k.p[f];
        if (d0 * d1 <= 0) return 0.0f;
        return (vn - vp) / mmax(tn - tp, 1e-5f);
    };
    f32 u2 = u * u, u3 = u2 * u;
    f32 h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    RigPose r;
    for (int f = 0; f < RP_COUNT; f++) {
        f32 va = a.p[f], vb = b.p[f];
        if (va == vb) { r[f] = va; continue; }
        r[f] = h00 * va + h10 * span * tangent(i, f) + h01 * vb + h11 * span * tangent(i + 1, f);
    }
    r[RP_WEAPON] = u < 0.5f ? a.p[RP_WEAPON] : b.p[RP_WEAPON];
    r[RP_WEAPON2] = u < 0.5f ? a.p[RP_WEAPON2] : b.p[RP_WEAPON2];
    r[RP_OFFHAND] = u < 0.5f ? a.p[RP_OFFHAND] : b.p[RP_OFFHAND];
    return r;
}

struct V2 { f32 x, z; };
// 根的座標（前、右）→ 這段動作開頭的座標
V2 rootToClip(const RigPose& p, f32 x, f32 z) {
    f32 a = p[RP_ROOT_YAW] * DEG, c = mcos(a), s = msin(a);
    // 角色面向前方 (0,-1)，轉 yaw 後：前 = (sin, cos)（以「右、前」為軸）
    return {p[RP_ROOT_SIDE] + x * c + z * s, p[RP_ROOT_FWD] - x * s + z * c};
}
V2 clipToRoot(const RigPose& p, f32 X, f32 Z) {
    f32 a = p[RP_ROOT_YAW] * DEG, c = mcos(a), s = msin(a);
    f32 dx = X - p[RP_ROOT_SIDE], dz = Z - p[RP_ROOT_FWD];
    return {dx * c - dz * s, dx * s + dz * c};
}

// 把腳「釘」在地上：根在移動時腳留在原地，離太遠就跨一步
void plantFeet(Clip& c, f32 stanceHalf, f32 stepLen, f32 stepTime, f32 lift) {
    int n = (int)c.frames.size();
    if (n < 2) return;
    struct Foot { V2 pos; f32 yaw; bool stepping; int f0, f1; V2 from, to; f32 yawFrom, yawTo; } ft[2];
    auto want = [&](int f, int s, V2& pos, f32& yaw) {
        const RigPose& p = c.frames[mclamp(f, 0, n - 1)];
        const f32* l = &p.v[s ? RP_LEGR_X : RP_LEGL_X];
        pos = rootToClip(p, (s ? stanceHalf : -stanceHalf) + l[0], l[2]);
        yaw = l[3] + p[RP_ROOT_YAW];
    };
    for (int s = 0; s < 2; s++) { want(0, s, ft[s].pos, ft[s].yaw); ft[s].stepping = false; }
    int stepFrames = mmax((int)(stepTime * c.fps + 0.5f), 3);
    std::vector<RigPose> src = c.frames;
    for (int f = 0; f < n; f++) {
        const RigPose& p = src[f];
        f32 spin = mabs(src[mmin(f + 1, n - 1)][RP_ROOT_YAW] - src[mmax(f - 1, 0)][RP_ROOT_YAW]) * c.fps * 0.5f;
        bool air = p[RP_ROOT_UP] > 0.015f || spin > 240;
        for (int s = 0; s < 2; s++) {
            Foot& F = ft[s];
            f32* l = &c.frames[f].v[s ? RP_LEGR_X : RP_LEGL_X];
            V2 w; f32 wy;
            want(f, s, w, wy);
            if (air || p[s ? RP_LEGR_Y : RP_LEGL_Y] > 0.02f) { F.pos = w; F.yaw = wy; F.stepping = false; continue; }   // 騰空或這隻腳被指定抬起來：照規格走
            if (F.stepping && f >= F.f1) { F.stepping = false; F.pos = F.to; F.yaw = F.yawTo; }
            if (!F.stepping) {
                f32 dx = w.x - F.pos.x, dz = w.z - F.pos.z, d = msqrt(dx * dx + dz * dz);
                bool last = f >= n - 1 - stepFrames;
                bool need = d > stepLen || mabs(wy - F.yaw) > 50 || (last && !c.loop && d > stepLen * 0.25f && f == n - 1 - stepFrames);
                if (need && !ft[1 - s].stepping) {
                    F.stepping = true; F.f0 = f; F.f1 = mmin(f + stepFrames, n - 1);
                    F.from = F.pos; F.yawFrom = F.yaw;
                    want(F.f1, s, F.to, F.yawTo);
                    // 根還在動的話多跨一點，落地後不會馬上又要跨
                    V2 w2; f32 y2; want(mmin(F.f1 + stepFrames, n - 1), s, w2, y2);
                    F.to.x += (w2.x - F.to.x) * 0.5f; F.to.z += (w2.z - F.to.z) * 0.5f;
                    ClipEvent e; e.t = F.f1 / c.fps; e.name = "step"; e.kind = hashStr("step"); e.v[0] = (f32)s;
                    c.events.push_back(e);
                }
            }
            V2 pos = F.pos; f32 yaw = F.yaw, up = 0, pitch = 0;
            if (F.stepping) {
                f32 u = (f32)(f - F.f0) / (f32)mmax(F.f1 - F.f0, 1), e = u * u * (3 - 2 * u);
                pos = {F.from.x + (F.to.x - F.from.x) * e, F.from.z + (F.to.z - F.from.z) * e};
                yaw = F.yawFrom + (F.yawTo - F.yawFrom) * e;
                up = lift * msin(u * PI); pitch = 18 * msin(u * PI) * (1 - u);
            }
            V2 loc = clipToRoot(p, pos.x, pos.z);
            l[0] = loc.x - (s ? stanceHalf : -stanceHalf); l[2] = loc.z; l[1] = p[s ? RP_LEGR_Y : RP_LEGL_Y] + up;
            l[3] = yaw - p[RP_ROOT_YAW]; l[4] = p[s ? RP_LEGR_PITCH : RP_LEGL_PITCH] + pitch;
        }
    }
}

void addEvents(const Json& spec, Clip& c) {
    const Json& ev = spec["events"];
    for (size_t i = 0; i < ev.size(); i++) {
        const Json& e = ev[i];
        ClipEvent o;
        o.t = e.f("t", 0);
        o.name = e.str("type", "event");
        o.kind = hashStr(o.name.c_str());
        const Json& v = e["v"];
        for (int k = 0; k < 4; k++) o.v[k] = v[k].f(0);
        if (e.has("until")) o.v[0] = e.f("until", 0);
        c.events.push_back(o);
    }
}

bool finishKeys(std::vector<Key>& K, const Json& spec, Clip& c);

bool bakeKeys(const Json& spec, const Json* poses, Clip& c, std::string* err) {
    const Json& keys = spec["keys"];
    if (!keys.isArr() || keys.size() < 1) { if (err) *err = c.name + "：keys 動作至少要有一個關鍵姿勢"; return false; }
    std::vector<Key> K;
    RigPose cur;
    if (spec.has("base") && !resolvePose(spec["base"], poses, cur, err)) return false;
    for (size_t i = 0; i < keys.size(); i++) {
        const Json& k = keys[i];
        if (k.has("pose")) {
            f32 root[4] = {cur[RP_ROOT_FWD], cur[RP_ROOT_SIDE], cur[RP_ROOT_UP], cur[RP_ROOT_YAW]};
            RigPose p;
            if (!resolvePose(k["pose"], poses, p, err)) return false;
            cur = p;
            for (int r = 0; r < 4; r++) cur[r] = root[r];      // 換姿勢不會把人拉回原點
        }
        if (k.has("mirror") && k["mirror"].boolean()) cur.mirror();
        if (k.has("set") && !setFields(cur, k["set"], err)) return false;
        Key key; key.t = k.f("t", K.empty() ? 0 : K.back().t + 0.2f); key.p = cur; key.stop = k.boolean("stop", false);
        if (!K.empty() && key.t <= K.back().t) { if (err) *err = c.name + "：關鍵姿勢的時間要一個比一個晚"; return false; }
        K.push_back(key);
    }
    return finishKeys(K, spec, c);
}

bool finishKeys(std::vector<Key>& K, const Json& spec, Clip& c) {
    if (K[0].t > 0) { Key k0 = K[0]; k0.t = 0; K.insert(K.begin(), k0); }
    c.duration = spec.f("duration", K.back().t);
    if (c.duration < K.back().t) c.duration = K.back().t;
    if (c.duration > K.back().t) { Key e = K.back(); e.t = c.duration; K.push_back(e); }
    if (c.loop) {             // 循環：最後一格等於第一格（根運動除外）
        Key e = K[0]; e.t = c.duration;
        for (int r = 0; r < 4; r++) e.p[r] = K.back().p[r];
        if (K.back().t >= c.duration - 1e-4f) K.back() = e; else K.push_back(e);
    }
    int n = mmax((int)(c.duration * c.fps + 0.5f), 1) + 1;
    c.frames.resize(n);
    for (int f = 0; f < n; f++) c.frames[f] = sampleKeys(K, mmin(f / c.fps, c.duration), c.loop, c.duration);
    std::string feet = spec.str("feet", "plant");
    if (feet == "plant") plantFeet(c, spec.f("stanceHalf", 0.055f), spec.f("stepLength", 0.13f), spec.f("stepTime", 0.2f), spec.f("stepLift", 0.05f));
    return true;
}


// 一連串的「揮擊」：每一下只要給武器從哪個方向揮到哪個方向，身體的扭轉、踏步、收招都自動補上，
// 而且每一下都會產生一個 hit 事件（什麼時候打得到、掃過哪個角度），玩法那邊直接拿來判定。
bool bakeStrokes(const Json& spec, const Json* poses, Clip& c, std::string* err) {
    RigPose base;
    if (spec.has("base") && !resolvePose(spec["base"], poses, base, err)) return false;
    const Json& st = spec["strokes"];
    if (!st.isArr() || st.size() < 1) { if (err) *err = c.name + "：strokes 動作至少要有一下"; return false; }
    std::vector<Key> K;
    std::vector<std::string> phrases;
    RigPose cur = base;
    f32 t = 0;
    K.push_back({0, cur, false});
    for (size_t i = 0; i < st.size(); i++) {
        const Json& j = st[i];
        std::string hand = j.str("hand", "R");
        bool both = hand == "both";
        int nh = both ? 2 : 1;
        f32 windup = j.f("windup", 0.14f), swing = j.f("swing", 0.11f), hold = j.f("hold", 0.07f);
        f32 lunge = j.f("lunge", 0.0f), side = j.f("side", 0.0f), hop = j.f("hop", 0.0f), turn = j.f("turn", 0.0f);
        f32 power = j.f("power", 1.0f);
        f32 crouch = j.f("crouch", 0.05f * power);
        f32 fwd0 = cur[RP_ROOT_FWD], side0 = cur[RP_ROOT_SIDE], yaw0 = cur[RP_ROOT_YAW];
        ClipEvent ev; ev.name = "hit"; ev.kind = hashStr("hit"); ev.v[3] = (f32)i;
        {   // 這一下的英文描述（給 Kimodo 的提示；@R／@L／@B 之後換成武器的名字）
            std::string w = both ? "@B" : hand == "L" ? "@L" : "@R", ph;
            std::string lead = hop > 0 ? "jumps up and " : lunge > 0.45f ? "lunges far forward and " : lunge > 0.16f ? "steps forward and " : lunge < -0.16f ? "steps back and " : crouch > 0.1f ? "crouches low and " : "";
            if (j.has("spin")) ph = lead + "spins around a full turn to the " + (j["spin"].f(360) >= 0 ? "right" : "left") + ", sweeping " + w + " in a wide horizontal circle";
            else {
                bool th = j.has("thrust");
                const Json& f0 = th ? j["thrust"] : j["from"]; const Json& f1 = th ? j["thrust"] : j["to"];
                f32 a0 = f0.isArr() ? f0[0].f() : 70, e0 = f0.isArr() ? f0[1].f() : 60, a1 = f1.isArr() ? f1[0].f() : -80, e1 = f1.isArr() ? f1[1].f() : -40;
                auto where = [](f32 az, f32 el) -> std::string {
                    const char* sd = az > 28 ? "right" : az < -28 ? "left" : "";
                    if (el > 100) return "above the head";
                    if (el > 28) return *sd ? std::string("the upper ") + sd : std::string("the top");
                    if (el < -28) return *sd ? std::string("the lower ") + sd : std::string("the bottom");
                    return *sd ? std::string("the ") + sd : std::string("the front");
                };
                if (th) ph = lead + "thrusts " + w + " straight " + (e0 > 28 ? "upward" : e0 < -28 ? "downward" : "forward") + " with full reach";
                else if (e0 > 100 || (e0 > 45 && mabs(a0) <= 28)) ph = lead + "raises " + w + " overhead and chops straight down";
                else if (e1 > 45 && e0 < 0) ph = lead + "swings " + w + " upward from " + where(a0, e0) + " to " + where(a1, e1);
                else if (mabs(e0) <= 28 && mabs(e1) <= 28) ph = lead + "swings " + w + " horizontally from " + where(a0, e0) + " to " + where(a1, e1);
                else ph = lead + "slashes " + w + " diagonally from " + where(a0, e0) + " to " + where(a1, e1);
            }
            phrases.push_back(ph);
        }
        if (j.has("spin")) {                       // 整個人轉一圈，武器橫在外面
            f32 spin = j["spin"].f(360);
            f32 sg = spin >= 0 ? 1.0f : -1.0f;
            Vec3 h = j["weapon"].vec3(Vec3(sg * -70, -6, 0));
            RigPose a = cur;
            a[RP_W_AZ] = h.x; a[RP_W_EL] = h.y; a[RP_ARMR_AZ] = mclamp(h.x * 0.7f, -80.0f, 80.0f); a[RP_ARMR_EL] = -18; a[RP_ARMR_REACH] = 0.8f;
            a[RP_TWIST] = -sg * 30 * power; a[RP_HIP_Y] = base[RP_HIP_Y] - crouch; a[RP_LEAN] = 6;
            a[RP_ROOT_YAW] = yaw0 - sg * 25 * power;
            if (cur[RP_WEAPON2] != 0) { a[RP_W2_AZ] = -h.x; a[RP_W2_EL] = h.y; a[RP_ARML_AZ] = -a[RP_ARMR_AZ]; a[RP_ARML_EL] = -18; a[RP_ARML_REACH] = 0.8f; }
            t += windup; K.push_back({t, a, true});
            RigPose b = a;
            b[RP_ROOT_YAW] = yaw0 + spin; b[RP_ROOT_FWD] = fwd0 + lunge; b[RP_ROOT_SIDE] = side0 + side;
            b[RP_TWIST] = sg * 22 * power; b[RP_ARMR_REACH] = 0.96f; b[RP_ARML_REACH] = cur[RP_WEAPON2] != 0 ? 0.96f : a[RP_ARML_REACH];
            if (hop > 0) { RigPose m = rigLerp(a, b, 0.5f); m[RP_ROOT_UP] = hop; m[RP_HIP_Y] = base[RP_HIP_Y]; K.push_back({t + swing * 0.5f, m, false}); }
            ev.t = t; ev.v[0] = t + swing; ev.v[1] = 0; ev.v[2] = 360;
            t += swing; K.push_back({t, b, false});
            RigPose d = b; d[RP_TWIST] = sg * 34 * power;
            t += hold; K.push_back({t, d, true});
            cur = d;
            // 轉完一圈就是原來的方向：把累計的圈數拿掉，後面的動作才不會多轉
            c.events.push_back(ev);
            continue;
        }
        bool thrust = j.has("thrust");
        Vec3 from = thrust ? j["thrust"].vec3() : j["from"].vec3(Vec3(70, 60, 0)), to = thrust ? from : j["to"].vec3(Vec3(-80, -40, 0));
        if (j["from"].isArr() && j["from"].size() == 2) from = Vec3(j["from"][0].f(), j["from"][1].f(), 0);
        if (j["to"].isArr() && j["to"].size() == 2) to = Vec3(j["to"][0].f(), j["to"][1].f(), 0);
        if (thrust && j["thrust"].size() == 2) from = to = Vec3(j["thrust"][0].f(), j["thrust"][1].f(), 0);
        RigPose A = cur, C = cur, D = cur;
        for (int h = 0; h < nh; h++) {
            bool left = both ? h == 1 : hand == "L";
            f32 m = left ? -1.0f : 1.0f;                       // 左手：角度左右對調
            int arm = left ? RP_ARML_AZ : RP_ARMR_AZ, w = left ? RP_W2_AZ : RP_W_AZ;
            f32 a0 = from.x * m * (both && left ? 1.0f : 1.0f), a1 = to.x * m;
            if (both && left) { a0 = -from.x; a1 = -to.x; }    // 兩手一起：左右對稱
            else if (left) { a0 = from.x; a1 = to.x; }
            f32 e0 = from.y, e1 = to.y;
            f32 bias = left ? -14.0f : 14.0f;
            if (thrust) {
                A[w] = a0; A[w + 1] = e0;
                A[arm] = bias * 2.6f + a0 * 0.3f; A[arm + 1] = -38 + e0 * 0.4f; A[arm + 2] = 0.42f;
                C[w] = a0; C[w + 1] = e0;
                C[arm] = a0 * 0.9f + bias * 0.3f; C[arm + 1] = e0 * 0.9f - 6; C[arm + 2] = 1.0f;
                D[w] = a0; D[w + 1] = e0; D[arm] = C[arm]; D[arm + 1] = C[arm + 1]; D[arm + 2] = 0.97f;
            } else {
                A[w] = a0; A[w + 1] = e0;
                A[arm] = mclamp(a0 * 0.72f, -105.0f, 105.0f) + bias * 0.4f; A[arm + 1] = mclamp(e0 * 0.62f - 6, -75.0f, 100.0f); A[arm + 2] = 0.66f;
                C[w] = a1; C[w + 1] = e1;
                C[arm] = mclamp(a1 * 0.72f, -105.0f, 105.0f) + bias * 0.4f; C[arm + 1] = mclamp(e1 * 0.62f - 6, -75.0f, 100.0f); C[arm + 2] = 0.9f;
                D[w] = a1 + (a1 - a0) * 0.1f; D[w + 1] = e1 + (e1 - e0) * 0.1f;
                D[arm] = C[arm] + (C[arm] - A[arm]) * 0.06f; D[arm + 1] = C[arm + 1] + (C[arm + 1] - A[arm + 1]) * 0.06f; D[arm + 2] = 0.86f;
            }
        }
        // 身體跟著武器走：往哪邊揮，胸口就往哪邊扭
        f32 a0 = both ? 0 : from.x, a1 = both ? 0 : to.x, e0 = from.y, e1 = to.y;
        if (thrust) { a0 = (hand == "L" ? -70.0f : 70.0f); a1 = -a0 * 0.6f; }
        A[RP_TWIST] = mclamp(a0 * 0.42f, -42.0f, 42.0f) * power; A[RP_HIP_YAW] = base[RP_HIP_YAW] + mclamp(a0 * 0.2f, -22.0f, 22.0f) * power;
        A[RP_LEAN] = base[RP_LEAN] - 3 - mmax(e0, 0.0f) * 0.06f * power; A[RP_HIP_Y] = base[RP_HIP_Y] - crouch * 0.4f;
        A[RP_ROOT_FWD] = fwd0 + lunge * 0.08f; A[RP_ROOT_SIDE] = side0 + side * 0.08f; A[RP_ROOT_YAW] = yaw0 + turn * 0.3f;
        C[RP_TWIST] = mclamp(a1 * 0.42f, -46.0f, 46.0f) * power; C[RP_HIP_YAW] = base[RP_HIP_YAW] + mclamp(a1 * 0.2f, -22.0f, 22.0f) * power;
        C[RP_LEAN] = base[RP_LEAN] + (9 + mmax(-e1, 0.0f) * 0.16f) * power + (thrust ? 10.0f : 0.0f); C[RP_HIP_Y] = base[RP_HIP_Y] - crouch - (thrust ? 0.03f : 0.0f);
        C[RP_ROOT_FWD] = fwd0 + lunge; C[RP_ROOT_SIDE] = side0 + side; C[RP_ROOT_YAW] = yaw0 + turn;
        C[RP_LOOK_PITCH] = mclamp(e1 * 0.15f, -12.0f, 12.0f);
        for (int f : {RP_TWIST, RP_HIP_YAW, RP_LEAN, RP_HIP_Y, RP_ROOT_FWD, RP_ROOT_SIDE, RP_ROOT_YAW, RP_LOOK_PITCH}) D[f] = C[f];
        D[RP_TWIST] = C[RP_TWIST] * 1.08f;
        A[RP_CAPE] = 12; C[RP_CAPE] = 40 * power; D[RP_CAPE] = 30 * power;
        t += windup; K.push_back({t, A, true});
        ev.t = t + swing * (thrust ? 0.35f : 0.15f);
        if (hop > 0) {                             // 跳起來打：揮到一半時在最高點
            RigPose M = rigLerp(A, C, 0.5f); M[RP_ROOT_UP] = hop; M[RP_HIP_Y] = base[RP_HIP_Y] + 0.02f;
            A[RP_HIP_Y] = base[RP_HIP_Y] - crouch - 0.05f; K.back().p = A;
            K.push_back({t + swing * 0.5f, M, false});
        }
        t += swing; K.push_back({t, C, false});
        ev.v[0] = t + 0.02f; ev.v[1] = thrust ? from.x : (from.x + to.x) * 0.5f; ev.v[2] = thrust ? 30.0f : mmin(mabs(to.x - from.x) + 40.0f, 360.0f);
        if (both) ev.v[2] = mmax(ev.v[2], 140.0f);
        c.events.push_back(ev);
        t += hold; K.push_back({t, D, true});
        cur = D;
    }
    // 收招
    f32 recover = spec.f("recover", 0.28f);
    RigPose e = base;
    for (int r = 0; r < 4; r++) e[r] = cur[r];
    e[RP_ROOT_UP] = 0;
    t += recover; K.push_back({t, e, false});
    ClipEvent ce; ce.name = "cancel"; ce.kind = hashStr("cancel"); ce.t = t - recover * spec.f("cancel", 0.85f);   // 這之後可以接下一招
    c.events.push_back(ce);
    // 連續好幾下一樣的（或只是左右手輪流）合成一句，描述才不會又長又重複
    auto sameHand = [](std::string x) { for (size_t k = 0; k + 1 < x.size(); k++) if (x[k] == '@' && x[k + 1] == 'L') x[k + 1] = 'R'; return x; };
    for (size_t i = 0; i < phrases.size();) {
        size_t n = 1;
        bool alt = false;
        while (i + n < phrases.size() && sameHand(phrases[i + n]) == sameHand(phrases[i])) { alt |= phrases[i + n] != phrases[i]; n++; }
        std::string ph = phrases[i];
        if (n > 1) ph += std::string(alt ? " with alternating hands" : "") + (n == 2 ? " twice" : n == 3 ? " three times in a row" : " again and again");
        c.hint += (i ? ", then " : "") + ph;
        i += n;
    }
    c.hint += ", then returns to a ready stance.";
    return finishKeys(K, spec, c);
}

// 走路／跑步的循環
bool bakeGait(const Json& spec, const Json* poses, Clip& c, std::string* err) {
    RigPose base;
    if (spec.has("base") && !resolvePose(spec["base"], poses, base, err)) return false;
    f32 speed = spec.f("speed", 0.8f);                 // 每秒幾個身高
    f32 cadence = spec.f("cadence", 1.9f);             // 每秒幾步
    f32 dirDeg = spec.f("direction", 0);               // 0 前、90 右、180 後、-90 左
    f32 duty = spec.f("duty", speed > 1.8f ? 0.36f : 0.6f);   // 一隻腳在地上的比例
    f32 liftH = spec.f("lift", speed > 1.8f ? 0.16f : 0.06f);
    f32 bounce = spec.f("bounce", speed > 1.8f ? 0.035f : 0.014f);
    f32 lean = spec.f("lean", speed > 1.8f ? 14.0f : 3.0f);
    f32 armSwing = spec.f("armSwing", speed > 1.8f ? 34.0f : 20.0f);
    f32 hipTurn = spec.f("hipTurn", speed > 1.8f ? 12.0f : 7.0f);
    f32 crouch = spec.f("crouch", speed > 1.8f ? 0.045f : 0.012f);
    bool arms = spec.boolean("arms", base[RP_WEAPON] == 0 && base[RP_WEAPON2] == 0);   // 手上沒東西才大幅擺手
    f32 T = 2.0f / mmax(cadence, 0.2f);
    c.duration = T; c.loop = true;
    int n = mmax((int)(T * c.fps + 0.5f), 4) + 1;
    T = (n - 1) / c.fps; c.duration = T;
    f32 travel = speed * T * duty;                     // 腳在地上的這段時間根走了多遠
    f32 dir = dirDeg * DEG, dx = msin(dir), dz = mcos(dir);
    f32 fwdness = dz, sideness = mabs(dx);
    c.frames.resize(n);
    for (int f = 0; f < n; f++) {
        f32 ph = (f32)f / (n - 1);
        RigPose p = base;
        f32 hipYaw = 0;
        for (int s = 0; s < 2; s++) {
            f32 q = ph + (s ? 0.5f : 0.0f); q -= mfloor(q);
            f32 along, up = 0, pitch = 0;
            if (q < duty) {                            // 踩在地上：相對根往後滑
                f32 u = q / duty;
                along = travel * (0.5f - u);
                pitch = u < 0.15f ? -14 * (1 - u / 0.15f) * msat(speed) : u > 0.7f ? 42 * (u - 0.7f) / 0.3f * msat(speed * 0.8f + 0.2f) : 0;
            } else {                                   // 抬起來往前擺
                f32 u = (q - duty) / (1 - duty), e = u * u * (3 - 2 * u);
                along = travel * (-0.5f + e);
                up = liftH * msin(mpow(u, 0.8f) * PI);
                pitch = 42 * (1 - u) * (1 - u) * msat(speed * 0.8f + 0.2f) - 14 * u * u * msat(speed);
            }
            f32* l = &p.v[s ? RP_LEGR_X : RP_LEGL_X];
            l[0] = base[s ? RP_LEGR_X : RP_LEGL_X] * 0.3f + along * dx;
            l[2] = along * dz + 0.02f * msat(speed);
            l[1] = up; l[4] = pitch * (0.4f + 0.6f * mabs(fwdness)) * (fwdness < -0.5f ? -0.4f : 1.0f);
            l[3] = (s ? 6.0f : -6.0f);
            hipYaw += (s ? -1.0f : 1.0f) * along / mmax(travel, 1e-4f) * hipTurn * fwdness;   // 哪隻腳在前，骨盆就往另一邊轉
        }
        f32 w = 2 * PI * ph;
        // 走路：兩腳都在地上時最低；跑步：單腳撐地時最低
        f32 vert = speed > 1.8f ? -mcos(2 * w + 2 * PI * duty) : mcos(2 * w + PI * duty);
        p[RP_HIP_Y] = base[RP_HIP_Y] * 0.5f - crouch + bounce * vert * 0.5f;
        p[RP_HIP_X] = -0.012f * msin(w + PI * duty) * (1 - sideness);
        p[RP_HIP_YAW] = base[RP_HIP_YAW] * 0.4f + hipYaw;
        p[RP_HIP_ROLL] = 2.5f * msin(w + PI * duty) * (1 - sideness);
        p[RP_TWIST] = base[RP_TWIST] * 0.4f - hipYaw * 1.7f;
        p[RP_LEAN] = base[RP_LEAN] + lean * fwdness;
        p[RP_SIDE] = base[RP_SIDE] + lean * 0.5f * dx;
        f32 sw = msin(w + PI * duty) * fwdness;         // 左腳在前時是正的
        if (arms) {
            f32 bend = speed > 1.8f ? 0.6f : 0.93f;
            p[RP_ARML_AZ] = -8; p[RP_ARML_EL] = -86 - sw * armSwing - (speed > 1.8f ? 6 : 0); p[RP_ARML_REACH] = bend - 0.03f * sw;
            p[RP_ARMR_AZ] = 8; p[RP_ARMR_EL] = -86 + sw * armSwing - (speed > 1.8f ? 6 : 0); p[RP_ARMR_REACH] = bend + 0.03f * sw;
        } else {
            p[RP_ARMR_EL] += sw * armSwing * 0.18f; p[RP_ARML_EL] -= sw * armSwing * 0.18f;
            p[RP_W_EL] += mcos(2 * w) * 2.5f;
        }
        p[RP_ROOT_FWD] = speed * T * ph * dz;
        p[RP_ROOT_SIDE] = speed * T * ph * dx;
        p[RP_CAPE] = base[RP_CAPE] + msat(speed * 0.35f) * 38 * fwdness + 4 * msin(2 * w);
        c.frames[f] = p;
    }
    for (int s = 0; s < 2; s++) {
        f32 q = duty - (s ? 0.5f : 0.0f); q -= mfloor(q);
        f32 land = 1 - (s ? 0.5f : 0.0f); land -= mfloor(land);
        ClipEvent e; e.t = land * T; e.name = "step"; e.kind = hashStr("step"); e.v[0] = (f32)s;
        c.events.push_back(e);
        (void)q;
    }
    return true;
}

bool bakeIdle(const Json& spec, const Json* poses, Clip& c, std::string* err) {
    RigPose base;
    if (spec.has("base") && !resolvePose(spec["base"], poses, base, err)) return false;
    if (spec.has("set") && !setFields(base, spec["set"], err)) return false;
    f32 T = spec.f("duration", 3.2f), amt = spec.f("amount", 1.0f);
    int n = mmax((int)(T * c.fps + 0.5f), 4) + 1;
    c.duration = (n - 1) / c.fps; c.loop = true;
    c.frames.resize(n);
    for (int f = 0; f < n; f++) {
        f32 w = 2 * PI * f / (n - 1);
        RigPose p = base;
        f32 br = msin(w), br2 = msin(w + 1.1f);
        p[RP_HIP_Y] += -0.004f * amt * (1 - mcos(w));
        p[RP_LEAN] += 1.2f * amt * br;
        p[RP_TWIST] += 1.5f * amt * msin(w * 0.5f + 0.4f) * 0;
        p[RP_ARML_EL] += 1.5f * amt * br2; p[RP_ARMR_EL] += 1.5f * amt * br2;
        p[RP_ARML_REACH] += 0.008f * amt * br; p[RP_ARMR_REACH] += 0.008f * amt * br;
        p[RP_W_EL] += 2.0f * amt * br2; p[RP_W2_EL] += 2.0f * amt * br2;
        p[RP_LOOK_PITCH] += 1.0f * amt * br;
        p[RP_CAPE] += 2.5f * amt * br2;
        c.frames[f] = p;
    }
    return true;
}
}  // namespace

bool bakeClip(const Json& spec, const Json* poses, Clip& out, std::string* err) {
    out = Clip();
    out.name = spec.str("name", "clip");
    out.fps = spec.f("fps", 30);
    out.loop = spec.boolean("loop", false);
    std::string type = spec.str("type", spec.has("keys") ? "keys" : spec.has("strokes") ? "strokes" : spec.has("speed") ? "gait" : "idle");
    bool ok = type == "keys" ? bakeKeys(spec, poses, out, err) : type == "strokes" ? bakeStrokes(spec, poses, out, err) : type == "gait" ? bakeGait(spec, poses, out, err) : type == "idle" ? bakeIdle(spec, poses, out, err) : false;
    if (!ok) { if (err && err->empty()) *err = out.name + "：不認得的動作種類 " + type; return false; }
    if (spec.boolean("mirror", false)) for (auto& f : out.frames) f.mirror();
    f32 rate = spec.f("rate", 1);                 // 整段加速或放慢
    if (rate != 1 && rate > 0.01f) { out.fps *= rate; out.duration /= rate; for (auto& e : out.events) e.t /= rate; }
    addEvents(spec, out);
    // 鍛造用的資料：種類、給 Kimodo 的描述、規格的雜湊
    out.kind = type;
    out.kimodo = spec["kimodo"];
    if (type == "gait") {
        f32 sp = spec.f("speed", 0.8f), dir = spec.f("direction", 0);
        while (dir > 180) dir -= 360;
        while (dir < -180) dir += 360;
        if (mabs(dir) > 135) out.hint = sp > 1.4f ? "runs backwards." : "walks backwards carefully.";
        else if (mabs(dir) > 45) out.hint = std::string(sp > 1.4f ? "runs sideways to the " : "steps sideways to the ") + (dir > 0 ? "right" : "left") + ", facing forward.";
        else out.hint = sp > 3.0f ? "sprints forward at full speed, leaning into the run." : sp > 1.4f ? "runs forward at a steady pace." : sp > 0.5f ? "walks forward." : "walks forward slowly and carefully.";
    } else if (type == "idle" || type == "keys") {
        // 照名字猜是什麼動作。騰空、跳躍的動作不寫描述（不鍛造）：那些是物理在移動角色，Kimodo 會另外再跳一次
        struct W { const char* k; const char* h; };
        static const W WORDS[] = {
            {"guard_break", "is hit hard while blocking, the guard is broken and the person stumbles backwards."},
            {"guard_hit", "holds @R up in a guard and absorbs a heavy blow, sliding back slightly."},
            {"guard", "holds @R up in front of the body in a defensive guard stance."}, {"block", "holds @R up in front of the body in a defensive guard stance."},
            {"air", ""}, {"fall", ""}, {"jump", ""}, {"land", ""}, {"launch", ""},
            {"getup", "gets up from lying on the back on the ground and stands in a ready stance."}, {"rise", "gets up from lying on the back on the ground and stands in a ready stance."},
            {"knock", "is knocked down hard and falls flat onto the back."},
            {"death", "is struck down, collapses and falls flat onto the back."}, {"die", "is struck down, collapses and falls flat onto the back."}, {"dead", ""}, {"down", ""},
            {"stagger", "is hit hard in the chest and staggers two steps backwards."},
            {"hurt", "is hit in the chest and flinches backwards."}, {"flinch", "is hit in the chest and flinches backwards."}, {"hit", "is hit in the chest and flinches backwards."},
            {"dodge", "@D"}, {"evade", "@D"}, {"roll", "dives into a forward roll and gets back up."},
            {"shout", "shouts loudly, raising @R high in the air."}, {"taunt", "shouts loudly, raising @R high in the air."}, {"roar", "roars with the arms spread wide."},
            {"flee", "runs away in panic."}, {"reload", "reloads the gun."}, {"throw", "throws something forward with one hand."},
            {"grab", "reaches forward, grabs someone with one hand and slams them down onto the ground."},
        };
        std::string low = out.name;
        for (auto& ch : low) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        bool found = false;
        for (auto& w : WORDS) if (low.find(w.k) != std::string::npos) { out.hint = w.h; found = true; break; }
        if (!found && type == "idle") out.hint = "stands in a ready combat stance, shifting weight slightly.";
        if (out.hint == "@D" && !out.frames.empty()) {             // 閃避：看根運動往哪邊
            const RigPose& e = out.frames.back();
            f32 fw = e[RP_ROOT_FWD] - out.frames[0][RP_ROOT_FWD], sd = e[RP_ROOT_SIDE] - out.frames[0][RP_ROOT_SIDE];
            out.hint = mabs(sd) > mabs(fw) ? std::string("quickly dodges with a side step to the ") + (sd > 0 ? "right." : "left.") : fw < 0 ? "quickly hops backwards to dodge." : "quickly dashes forward.";
        }
    }
    out.hash = jsonHash(spec, poses ? jsonHash(*poses, MOTION_VERSION) : MOTION_VERSION);
    return true;
}

// ---------------------------------------------------------------- 鍛造出來的骨頭姿勢
void Clip::poseAt(const Skeleton& sk, f32 t, Pose& out) const {
    int n = (int)mmin(baked.size(), frames.size());
    if (n < 1) { poseRest(sk, out); return; }
    f32 f = t * fps, span = (f32)(n - 1);
    if (loop && span > 0) f -= mfloor(f / span) * span;
    f = mclamp(f, 0.0f, span);
    int i = n > 1 ? mmin((int)f, n - 2) : 0;
    f32 u = n > 1 ? f - i : 0;
    const PoseKey& a = baked[i]; const PoseKey& b = baked[n > 1 ? i + 1 : i];
    const f32 leg = sk.thigh + sk.shin;
    out.hips = sk.rest[B_HIPS] + lerp(a.hips, b.hips, u) * leg;
    for (int k = 0; k < B_BODY; k++) out.rot[k] = nlerp(a.rot[k], b.rot[k], u);
    out.rot[B_PROP_R] = out.rot[B_HAND_R]; out.rot[B_PROP_L] = out.rot[B_HAND_L];
    f32 cape = frames[i][RP_CAPE] + (frames[mmin(i + 1, n - 1)][RP_CAPE] - frames[i][RP_CAPE]) * u;
    out.rot[B_BACK] = norm(out.rot[B_CHEST] * qx(-cape * DEG));
    for (int k = B_AUX0; k < B_COUNT; k++) out.rot[k] = sk.parent[k] >= 0 ? out.rot[sk.parent[k]] : out.rot[B_CHEST];
    poseTwist(sk, out);
}

// 四元數 ↔ 48 位元：最大的那個分量不存（2 位元記是哪一個），其餘三個各 15 位元
static void putQuat(Quat q, u8* o) {
    f32 v[4] = {q.x, q.y, q.z, q.w};
    int big = 0;
    for (int k = 1; k < 4; k++) if (mabs(v[k]) > mabs(v[big])) big = k;
    f32 sg = v[big] < 0 ? -1.0f : 1.0f;
    u64 bits = (u64)big;
    int sh = 2;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        int iv = (int)mfloor(mclamp(v[k] * sg * 1.41421356f, -1.0f, 1.0f) * 16383.0f + 0.5f) + 16384;
        bits |= (u64)(iv & 0x7fff) << sh; sh += 15;
    }
    for (int k = 0; k < 6; k++) o[k] = (u8)(bits >> (k * 8));
}
static Quat getQuat(const u8* o) {
    u64 bits = 0;
    for (int k = 0; k < 6; k++) bits |= (u64)o[k] << (k * 8);
    int big = (int)(bits & 3), sh = 2;
    f32 v[4], sum = 0;
    for (int k = 0; k < 4; k++) {
        if (k == big) continue;
        v[k] = ((f32)((bits >> sh) & 0x7fff) - 16384.0f) / 16383.0f * 0.70710678f; sh += 15;
        sum += v[k] * v[k];
    }
    v[big] = msqrt(mmax(1.0f - sum, 0.0f));
    return norm(Quat(v[0], v[1], v[2], v[3]));
}
enum { POSEKEY_BYTES = 6 + (B_BODY - 2) * 6 };
void packPoseKeys(const std::vector<PoseKey>& keys, std::vector<u8>& out) {
    out.assign(keys.size() * POSEKEY_BYTES, 0);
    for (size_t f = 0; f < keys.size(); f++) {
        u8* o = &out[f * POSEKEY_BYTES];
        const f32 h[3] = {keys[f].hips.x, keys[f].hips.y, keys[f].hips.z};
        for (int k = 0; k < 3; k++) { int iv = (int)mfloor(mclamp(h[k], -3.99f, 3.99f) * 8192.0f + 0.5f); o[k * 2] = (u8)(iv & 255); o[k * 2 + 1] = (u8)((iv >> 8) & 255); }
        o += 6;
        for (int b = 0; b < B_BODY; b++) { if (b == B_TWIST_L || b == B_TWIST_R) continue; putQuat(keys[f].rot[b], o); o += 6; }
    }
}
bool unpackPoseKeys(const u8* data, size_t size, size_t frames, std::vector<PoseKey>& out) {
    out.clear();
    if (!data || frames == 0 || size != frames * POSEKEY_BYTES) return false;
    out.resize(frames);
    for (size_t f = 0; f < frames; f++) {
        const u8* o = data + f * POSEKEY_BYTES;
        f32 h[3];
        for (int k = 0; k < 3; k++) { i16 iv = (i16)(u16)(o[k * 2] | (o[k * 2 + 1] << 8)); h[k] = iv / 8192.0f; }
        out[f].hips = Vec3(h[0], h[1], h[2]);
        o += 6;
        for (int b = 0; b < B_BODY; b++) { if (b == B_TWIST_L || b == B_TWIST_R) { out[f].rot[b] = Quat(); continue; } out[f].rot[b] = getQuat(o); o += 6; }
    }
    return true;
}

int offhandWrist(const Skeleton& sk, const RigPose& rp, const Pose& pose, Vec3& wrist) {
    int off = rp[RP_OFFHAND] > 0.5f ? 0 : rp[RP_OFFHAND] < -0.5f ? 1 : -1;
    if (off < 0) return -1;
    int main = 1 - off, mode = (int)(rp[main ? RP_WEAPON : RP_WEAPON2] + 0.5f);
    if (!mode) return -1;
    Vec3 j[B_COUNT];
    poseJoints(sk, pose, j);
    int pb = main ? B_PROP_R : B_PROP_L, ha = off ? B_HAND_R : B_HAND_L, ua = off ? B_UARM_R : B_UARM_L, fa = off ? B_FARM_R : B_FARM_L;
    Quat pq = norm(pose.rot[pb] * sk.restRot[pb]);
    Vec3 along = rot(pq, rp[RP_OFFHAND] < 0 ? Vec3(0, 0, 1) : mode == 2 ? Vec3(0, 0, -1) : Vec3(0, 1, 0));
    Vec3 w0 = j[pb] - rot(pose.rot[ha], sk.grip[off] - sk.rest[ha]);      // 握距為 0 時的手腕位置
    f32 dist = rp[RP_OFF_DIST] * sk.height;
    if (rp[RP_OFFHAND] > 0) dist = offhandSlide(w0 - j[ua], along, dist, (len(sk.rest[fa] - sk.rest[ua]) + len(sk.rest[ha] - sk.rest[fa])) * 0.97f, sk.scale);
    wrist = w0 + along * dist;
    return off;
}
void poseOffhand(const Skeleton& sk, const RigPose& rp, Pose& pose) {
    Vec3 wrist;
    int off = offhandWrist(sk, rp, pose, wrist);
    if (off < 0) return;
    poseLimbIk(sk, pose, off ? B_UARM_R : B_UARM_L, off ? B_FARM_R : B_FARM_L, off ? B_HAND_R : B_HAND_L, wrist);
    poseTwist(sk, pose);
}

bool bakeMotionSet(const Json& spec, MotionSet& out, std::string* err) {
    const Json& poses = spec["poses"];
    const Json& clips = spec["clips"];
    for (size_t i = 0; i < clips.size(); i++) {
        Clip c;
        std::string e;
        if (!bakeClip(clips[i], poses.isObj() ? &poses : nullptr, c, &e)) { if (err) *err = e; return false; }
        int at = out.index(c.name);
        if (at >= 0) out.clips[at] = c; else out.clips.push_back(c);     // 同名的後面蓋掉前面（可以改寫內建動作）
    }
    return true;
}

}  // namespace mo
