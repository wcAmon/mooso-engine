// 內建動作庫：每一種武器風格一份「動作規格」（JSON 文字）。
// 這些規格和 agent 自己寫的規格是同一種格式，所以也是最好的範例：
//   mooso motions sword > my_motions.json   拿出來改，再交回去烘。
#include <stdio.h>
#include <string.h>

#include "motion.h"

namespace mo {
namespace {

// 所有風格共用。%B% 是平常的架式，%G% 是防禦的架式。
const char* const COMMON = R"JSON(
  {"name":"idle","type":"idle","base":"%B%"},
  {"name":"walk","type":"gait","base":"%B%","speed":0.8,"cadence":1.9},
  {"name":"run","type":"gait","base":"%B%","speed":3.0,"cadence":3.1},
  {"name":"sprint","type":"gait","base":"%B%","speed":4.4,"cadence":3.6,"lean":22},
  {"name":"walk_back","type":"gait","base":"%B%","speed":0.6,"cadence":1.9,"direction":180},
  {"name":"strafe_l","type":"gait","base":"%B%","speed":0.8,"cadence":2.0,"direction":-90},
  {"name":"strafe_r","type":"gait","base":"%B%","speed":0.8,"cadence":2.0,"direction":90},
  {"name":"jump","feet":"free","base":"%B%","keys":[
    {"t":0},
    {"t":0.07,"set":{"hipY":-0.14,"lean":18}},
    {"t":0.2,"set":{"hipY":0.0,"lean":-4,"legL.y":0.10,"legL.z":0.10,"legL.pitch":30,"legR.y":0.04,"legR.z":-0.12,"legR.pitch":40,"cape":30}}]},
  {"name":"fall","type":"idle","base":"%B%","duration":0.8,"amount":2,
    "set":{"legL.y":0.12,"legL.z":0.10,"legL.pitch":25,"legR.y":0.05,"legR.z":-0.10,"legR.pitch":35,"lean":6,"cape":55}},
  {"name":"land","feet":"free","base":"%B%","keys":[
    {"t":0,"set":{"hipY":-0.2,"lean":24}},
    {"t":0.3,"pose":"%B%"}]},
  {"name":"guard","type":"idle","base":"%G%","amount":0.6},
  {"name":"guard_hit","base":"%G%","keys":[
    {"t":0},
    {"t":0.06,"set":{"rootFwd":-0.07,"lean":-7,"hipY":-0.09}},
    {"t":0.32,"pose":"%G%","set":{"rootFwd":-0.1}}]},
  {"name":"guard_break","base":"%G%","keys":[
    {"t":0},
    {"t":0.1,"set":{"rootFwd":-0.2,"lean":-20,"armR.az":80,"armR.el":20,"armR.reach":0.9,"armL.az":-80,"armL.el":10,"armL.reach":0.9,"wEl":100,"lookPitch":20}},
    {"t":0.75,"set":{"rootFwd":-0.3,"lean":-10}},
    {"t":1.0,"pose":"%B%","set":{"rootFwd":-0.3}}]},
  {"name":"hit","base":"%B%","keys":[
    {"t":0},
    {"t":0.07,"set":{"lean":-16,"twist":18,"lookPitch":12,"rootFwd":-0.1,"hipY":-0.05}},
    {"t":0.42,"pose":"%B%","set":{"rootFwd":-0.16}}]},
  {"name":"stagger","base":"%B%","keys":[
    {"t":0},
    {"t":0.1,"set":{"lean":-24,"twist":-22,"lookPitch":20,"rootFwd":-0.3,"hipY":-0.07,"armL.el":10,"armL.az":-70,"armL.reach":0.9}},
    {"t":0.4,"set":{"lean":14,"twist":8,"rootFwd":-0.5,"hipY":-0.1}},
    {"t":0.8,"pose":"%B%","set":{"rootFwd":-0.55}}]},
  {"name":"air_hit","type":"idle","base":"%B%","duration":0.6,"amount":3,
    "set":{"hipPitch":-55,"lookPitch":40,"legL.y":0.2,"legL.z":0.28,"legL.pitch":30,"legR.y":0.12,"legR.z":0.2,"legR.pitch":30,
           "armL.az":-80,"armL.el":20,"armL.reach":0.9,"armR.az":80,"armR.el":10,"armR.reach":0.9,"weapon":0,"offhand":0,"cape":-30}},
  {"name":"knockdown","feet":"free","base":"%B%","keys":[
    {"t":0},
    {"t":0.14,"set":{"lean":-20,"hipPitch":-30,"hipY":-0.06,"rootFwd":-0.3,"lookPitch":30,"armL.az":-70,"armL.el":10,"armL.reach":0.9,"armR.az":70,"armR.el":10,"armR.reach":0.9,"offhand":0,"legL.z":0.12,"legR.z":0.06}},
    {"t":0.46,"pose":"down","set":{"rootFwd":-0.85}},
    {"t":0.54,"set":{"hipY":-0.455,"rootFwd":-0.92}},
    {"t":0.66,"set":{"hipY":-0.47,"rootFwd":-0.95}}]},
  {"name":"down","type":"idle","base":"down","amount":0.3},
  {"name":"getup","feet":"free","base":"down","keys":[
    {"t":0},
    {"t":0.32,"set":{"hipPitch":-20,"hipY":-0.3,"hipZ":-0.08,"lean":40,"lookPitch":0,"legL.z":0.12,"legL.pitch":0,"legR.z":-0.05,"legR.pitch":25,"armL.az":-30,"armL.el":-60,"armR.az":30,"armR.el":-60}},
    {"t":0.75,"pose":"%B%"}]},
  {"name":"death","feet":"free","base":"%B%","keys":[
    {"t":0},
    {"t":0.2,"set":{"lean":-26,"hipPitch":-25,"hipY":-0.08,"rootFwd":-0.2,"lookPitch":35,"armL.az":-60,"armL.el":0,"armL.reach":0.85,"armR.az":60,"armR.el":0,"armR.reach":0.85,"offhand":0}},
    {"t":0.7,"pose":"down","set":{"rootFwd":-0.6}},
    {"t":0.8,"set":{"hipY":-0.455}},
    {"t":0.95,"set":{"hipY":-0.47}}]},
  {"name":"dodge","base":"%B%","stepTime":0.12,"keys":[
    {"t":0},
    {"t":0.07,"set":{"hipY":-0.15,"lean":28}},
    {"t":0.3,"set":{"rootFwd":1.2,"hipY":-0.13,"lean":24,"cape":60}},
    {"t":0.46,"pose":"%B%","set":{"rootFwd":1.3}}]},
  {"name":"dodge_back","base":"%B%","stepTime":0.12,"keys":[
    {"t":0},
    {"t":0.07,"set":{"hipY":-0.13,"lean":10}},
    {"t":0.18,"set":{"rootFwd":-0.6,"rootUp":0.12,"hipY":-0.04,"lean":14,"legL.y":0.06,"legR.y":0.08}},
    {"t":0.32,"set":{"rootFwd":-1.1,"rootUp":0,"hipY":-0.14,"lean":20,"legL.y":0,"legR.y":0}},
    {"t":0.5,"pose":"%B%","set":{"rootFwd":-1.15}}]},
  {"name":"shout","base":"%B%","keys":[
    {"t":0},
    {"t":0.25,"set":{"armR.az":25,"armR.el":80,"armR.reach":0.95,"wAz":0,"wEl":95,"lean":-10,"lookPitch":18,"offhand":0,"armL.az":-45,"armL.el":-35,"armL.reach":0.6},"stop":true},
    {"t":0.8,"set":{"armR.el":86,"lean":-12}},
    {"t":1.15,"pose":"%B%"}]}
)JSON";

const char* const MELEE = R"JSON(
  {"name":"light1","base":"%B%","strokes":[{"from":[75,60],"to":[-85,-40],"lunge":0.22}],"recover":0.3},
  {"name":"light2","base":"%B%","strokes":[{"from":[-100,10],"to":[100,-10],"lunge":0.2,"windup":0.12}],"recover":0.3},
  {"name":"light3","base":"%B%","strokes":[{"from":[80,-30],"to":[-70,50],"lunge":0.2,"windup":0.12}],"recover":0.3},
  {"name":"light4","base":"%B%","strokes":[{"from":[10,150],"to":[0,-45],"lunge":0.3,"power":1.2,"windup":0.16}],"recover":0.32},
  {"name":"light5","base":"%B%","strokes":[{"spin":360,"swing":0.3,"lunge":0.2}],"recover":0.34},
  {"name":"light6","base":"%B%","strokes":[{"thrust":[0,0],"lunge":0.55,"windup":0.16,"power":1.2}],"recover":0.4},
  {"name":"heavy1","base":"%B%","strokes":[{"from":[40,-75],"to":[-10,115],"lunge":0.18,"power":1.3,"windup":0.2,"swing":0.13}],"recover":0.36},
  {"name":"heavy2","base":"%B%","strokes":[{"thrust":[0,2],"lunge":0.9,"windup":0.22,"swing":0.14,"power":1.3}],"recover":0.42},
  {"name":"heavy3","base":"%B%","strokes":[
     {"from":[85,55],"to":[-85,-35],"lunge":0.18,"windup":0.12},
     {"from":[-90,45],"to":[90,-35],"lunge":0.18,"windup":0.1},
     {"spin":360,"swing":0.3,"windup":0.1,"lunge":0.15}],"recover":0.36},
  {"name":"heavy4","base":"%B%","strokes":[{"from":[0,165],"to":[0,-62],"hop":0.32,"lunge":0.5,"power":1.6,"windup":0.24,"swing":0.2}],"recover":0.5},
  {"name":"dash_attack","base":"%B%","stepTime":0.12,"strokes":[{"from":[95,10],"to":[-95,-8],"lunge":1.1,"windup":0.12,"swing":0.16,"power":1.2}],"recover":0.36},
  {"name":"jump_attack","feet":"free","base":"%B%","strokes":[{"from":[0,150],"to":[0,-70],"windup":0.12,"swing":0.12,"power":1.4,"crouch":0}],"recover":0.3}
)JSON";

const char* const DUAL = R"JSON(
  {"name":"light1","base":"%B%","rate":1.2,"strokes":[{"from":[70,40],"to":[-70,-30],"lunge":0.2}],"recover":0.26},
  {"name":"light2","base":"%B%","rate":1.2,"strokes":[{"hand":"L","from":[-70,40],"to":[70,-30],"lunge":0.2,"windup":0.1}],"recover":0.26},
  {"name":"light3","base":"%B%","rate":1.2,"strokes":[{"hand":"both","from":[80,50],"to":[-60,-40],"lunge":0.22,"windup":0.12}],"recover":0.28},
  {"name":"light4","base":"%B%","rate":1.2,"strokes":[{"thrust":[0,0],"lunge":0.3,"windup":0.1},{"hand":"L","thrust":[0,0],"lunge":0.2,"windup":0.08}],"recover":0.28},
  {"name":"light5","base":"%B%","rate":1.2,"strokes":[{"spin":360,"swing":0.26,"lunge":0.25}],"recover":0.3},
  {"name":"light6","base":"%B%","rate":1.2,"strokes":[{"hand":"both","thrust":[0,0],"lunge":0.6,"windup":0.14,"power":1.2}],"recover":0.36},
  {"name":"heavy1","base":"%B%","strokes":[{"hand":"both","from":[40,-70],"to":[20,110],"lunge":0.15,"power":1.2,"windup":0.16}],"recover":0.32},
  {"name":"heavy2","base":"%B%","stepTime":0.1,"strokes":[{"hand":"both","thrust":[0,0],"lunge":1.3,"windup":0.14,"swing":0.14}],"recover":0.36},
  {"name":"heavy3","base":"%B%","strokes":[{"spin":360,"swing":0.22,"windup":0.1,"lunge":0.2},{"spin":360,"swing":0.22,"windup":0.04,"lunge":0.2},{"spin":360,"swing":0.24,"windup":0.04,"lunge":0.2,"hop":0.12}],"recover":0.36},
  {"name":"heavy4","base":"%B%","strokes":[{"hand":"both","from":[30,160],"to":[20,-62],"hop":0.4,"lunge":0.5,"power":1.5,"windup":0.2,"swing":0.2}],"recover":0.45},
  {"name":"dash_attack","base":"%B%","stepTime":0.1,"strokes":[{"hand":"both","from":[90,10],"to":[-60,-8],"lunge":1.3,"windup":0.1,"swing":0.14}],"recover":0.32},
  {"name":"jump_attack","feet":"free","base":"%B%","strokes":[{"hand":"both","from":[20,150],"to":[10,-70],"windup":0.1,"swing":0.12,"crouch":0}],"recover":0.3}
)JSON";

const char* const SHIELD = R"JSON(
  {"name":"bash","base":"%B%","strokes":[{"hand":"L","thrust":[-10,0],"lunge":0.5,"windup":0.14,"power":1.2}],"recover":0.34}
)JSON";

const char* const BOW = R"JSON(
  {"name":"aim","type":"idle","base":"bow_draw","amount":0.4},
  {"name":"shoot","base":"bow","keys":[
    {"t":0},
    {"t":0.2,"pose":"bow_draw","set":{"offDist":0.10}},
    {"t":0.42,"set":{"offDist":0.40},"stop":true},
    {"t":0.5,"set":{"offDist":0.41}},
    {"t":0.54,"set":{"offDist":0.08,"armL.reach":1.0}},
    {"t":0.62,"set":{"offhand":0,"armR.az":60,"armR.el":10,"armR.reach":0.7}},
    {"t":0.95,"pose":"bow"}],
   "events":[{"t":0.5,"type":"fire"},{"t":0.72,"type":"cancel"}]},
  {"name":"shoot_fast","base":"bow_draw","rate":1.5,"keys":[
    {"t":0,"set":{"offDist":0.12}},
    {"t":0.22,"set":{"offDist":0.40},"stop":true},
    {"t":0.27,"set":{"offDist":0.08}},
    {"t":0.42,"set":{"offDist":0.12}}],
   "events":[{"t":0.24,"type":"fire"},{"t":0.3,"type":"cancel"}]},
  {"name":"shoot_up","base":"bow","keys":[
    {"t":0},
    {"t":0.22,"pose":"bow_draw","set":{"offDist":0.10,"armL.el":55,"lean":-14,"lookPitch":35}},
    {"t":0.5,"set":{"offDist":0.40},"stop":true},
    {"t":0.58,"set":{"offDist":0.08}},
    {"t":1.0,"pose":"bow"}],
   "events":[{"t":0.54,"type":"fire"},{"t":0.75,"type":"cancel"}]},
  {"name":"kick","base":"bow","keys":[
    {"t":0},
    {"t":0.14,"set":{"legR.y":0.2,"legR.z":0.05,"lean":-8,"hipY":-0.02},"stop":true},
    {"t":0.24,"set":{"legR.y":0.3,"legR.z":0.48,"legR.pitch":-20,"lean":-16,"rootFwd":0.1}},
    {"t":0.34,"set":{"legR.y":0.28,"legR.z":0.5}},
    {"t":0.62,"pose":"bow","set":{"rootFwd":0.1}}],
   "events":[{"t":0.2,"type":"hit","until":0.34,"v":[0.34,0,60,0]},{"t":0.5,"type":"cancel"}]}
)JSON";

const char* const GUN = R"JSON(
  {"name":"aim","type":"idle","base":"%A%","amount":0.35},
  {"name":"aim_walk","type":"gait","base":"%A%","speed":0.7,"cadence":1.9,"hipTurn":3,"bounce":0.008},
  {"name":"aim_back","type":"gait","base":"%A%","speed":0.6,"cadence":1.9,"direction":180,"hipTurn":3,"bounce":0.008},
  {"name":"aim_left","type":"gait","base":"%A%","speed":0.7,"cadence":2.0,"direction":-90,"bounce":0.008},
  {"name":"aim_right","type":"gait","base":"%A%","speed":0.7,"cadence":2.0,"direction":90,"bounce":0.008},
  {"name":"fire","base":"%A%","keys":[
    {"t":0},
    {"t":0.035,"set":{"armR.reach":%K%,"wEl":%U%,"lean":3,"twist":-27}},
    {"t":0.14,"pose":"%A%"}],
   "events":[{"t":0,"type":"fire"},{"t":0.08,"type":"cancel"}]},
  {"name":"reload","base":"%B%","keys":[
    {"t":0},
    {"t":0.25,"set":{"wEl":25,"wAz":-35,"offhand":0,"armL.az":-10,"armL.el":-55,"armL.reach":0.55}},
    {"t":0.6,"set":{"armL.az":-25,"armL.el":-80,"armL.reach":0.75}},
    {"t":1.0,"set":{"armL.az":-10,"armL.el":-55,"armL.reach":0.55}},
    {"t":1.2,"set":{"armL.az":-5,"armL.el":-48,"armL.reach":0.5},"stop":true},
    {"t":1.5,"pose":"%B%"}],
   "events":[{"t":1.2,"type":"reloaded"},{"t":1.35,"type":"cancel"}]},
  {"name":"melee","base":"%B%","strokes":[{"thrust":[-10,-5],"lunge":0.35,"windup":0.14,"power":1.1}],"recover":0.34}
)JSON";

const char* const UNARMED = R"JSON(
  {"name":"light1","base":"%B%","strokes":[{"hand":"L","thrust":[0,2],"lunge":0.15,"windup":0.08,"swing":0.08}],"recover":0.2},
  {"name":"light2","base":"%B%","strokes":[{"thrust":[0,2],"lunge":0.2,"windup":0.1,"swing":0.09,"power":1.2}],"recover":0.26},
  {"name":"light3","base":"%B%","strokes":[{"hand":"L","from":[-90,5],"to":[40,0],"lunge":0.2,"windup":0.12}],"recover":0.28},
  {"name":"heavy1","base":"%B%","strokes":[{"from":[30,-70],"to":[0,80],"lunge":0.2,"power":1.3,"windup":0.16}],"recover":0.34},
  {"name":"heavy2","base":"%B%","keys":[
    {"t":0},
    {"t":0.14,"set":{"legR.y":0.2,"legR.z":0.05,"lean":-8},"stop":true},
    {"t":0.24,"set":{"legR.y":0.32,"legR.z":0.5,"legR.pitch":-20,"lean":-18,"rootFwd":0.15}},
    {"t":0.34,"set":{"legR.y":0.3,"legR.z":0.52}},
    {"t":0.62,"pose":"%B%","set":{"rootFwd":0.15}}],
   "events":[{"t":0.2,"type":"hit","until":0.34,"v":[0.34,0,60,0]},{"t":0.5,"type":"cancel"}]}
)JSON";

std::string subst(std::string s, const char* key, const std::string& val) {
    size_t at = 0, kl = strlen(key);
    while ((at = s.find(key, at)) != std::string::npos) { s.replace(at, kl, val); at += val.size(); }
    return s;
}
struct Style { const char* name; const char* base; const char* guard; const char* aim; const char* parts[3]; f32 rate; const char* kick; const char* up; };
const Style STYLES[] = {
    {"sword", "sword", "guard", "", {MELEE, nullptr, nullptr}, 1.0f, "", ""},
    {"spear", "spear", "spear_guard", "", {MELEE, nullptr, nullptr}, 1.0f, "", ""},
    {"greatsword", "greatsword", "great_guard", "", {MELEE, nullptr, nullptr}, 0.82f, "", ""},
    {"dual", "dual", "dual_guard", "", {DUAL, nullptr, nullptr}, 1.0f, "", ""},
    {"shield", "shield", "shield_guard", "", {MELEE, SHIELD, nullptr}, 1.0f, "", ""},
    {"bow", "bow", "bow_guard", "", {BOW, nullptr, nullptr}, 1.0f, "", ""},
    {"rifle", "rifle", "rifle", "rifle_aim", {GUN, nullptr, nullptr}, 1.0f, "0.32", "4"},
    {"pistol", "pistol", "pistol", "pistol_aim", {GUN, nullptr, nullptr}, 1.0f, "0.8", "14"},
    {"unarmed", "ready", "fist_guard", "", {UNARMED, nullptr, nullptr}, 1.0f, "", ""},
};
// 各風格自己的防禦架式
const char* const POSES = R"JSON(
  "spear_guard": {"base":"spear","set":{"armR.az":40,"armR.el":-30,"armR.reach":0.5,"wAz":-60,"wEl":35,"offDist":0.34,"hipY":-0.06,"lean":6}},
  "great_guard": {"base":"greatsword","set":{"armR.az":10,"armR.el":-18,"armR.reach":0.5,"wAz":-50,"wEl":70,"hipY":-0.06,"lean":6}},
  "dual_guard": {"base":"dual","set":{"armR.az":14,"armR.el":-8,"armR.reach":0.5,"wAz":-60,"wEl":50,"armL.az":-14,"armL.el":-14,"armL.reach":0.5,"w2Az":60,"w2El":50,"hipY":-0.08,"lean":8}},
  "shield_guard": {"base":"shield","set":{"armL.az":-6,"armL.el":-6,"armL.reach":0.5,"armL.elbow":50,"hipY":-0.08,"lean":8,"armR.az":45,"armR.el":-45}},
  "bow_guard": {"base":"bow","set":{"armL.az":-10,"armL.el":-10,"armL.reach":0.6,"w2Az":40,"w2El":60,"hipY":-0.06,"lean":6}},
  "fist_guard": {"base":"ready","set":{"armL.az":-12,"armL.el":2,"armL.reach":0.42,"armR.az":12,"armR.el":0,"armR.reach":0.4,"hipY":-0.06,"lean":8}}
)JSON";
}  // namespace

std::vector<std::string> motionStyles() {
    std::vector<std::string> r;
    for (auto& s : STYLES) r.push_back(s.name);
    return r;
}

std::string builtinMotions(const std::string& style) {
    const Style* st = &STYLES[0];
    for (auto& s : STYLES) if (style == s.name) st = &s;
    std::string body = COMMON;
    for (const char* part : st->parts) if (part) { body += ","; body += part; }
    body = subst(body, "%B%", st->base);
    body = subst(body, "%G%", st->guard);
    body = subst(body, "%A%", st->aim);
    body = subst(body, "%K%", st->kick);
    body = subst(body, "%U%", st->up);
    std::string out = "{\n\"style\": \"" + std::string(st->name) + "\",\n\"poses\": {" + POSES + "},\n\"clips\": [" + body + "]\n}\n";
    if (st->rate != 1.0f) {      // 重武器：攻擊整體放慢
        char buf[64]; snprintf(buf, sizeof buf, "\"rate\":%.2f,\"strokes\"", st->rate);
        out = subst(out, "\"strokes\"", buf);
    }
    return out;
}

}  // namespace mo
