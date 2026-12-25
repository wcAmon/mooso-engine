// 遊戲包 → 規則（GameDef）。不碰繪圖，伺服器與測試也用這一份。
#include "game.h"

namespace mo {
namespace {
u8 hitFlags(const Json& j) {
    u8 f = 0;
    for (size_t i = 0; i < j.size(); i++) {
        const std::string& s = j[i].str();
        if (s == "guardBreak") f |= HF_GUARD_BREAK; else if (s == "launch") f |= HF_LAUNCH; else if (s == "knockdown") f |= HF_KNOCKDOWN; else if (s == "pull") f |= HF_PULL;
    }
    return f;
}
int findName(const std::vector<std::string>& v, const std::string& n) { for (size_t i = 0; i < v.size(); i++) if (v[i] == n) return (int)i; return -1; }
}  // namespace

bool GameDef::addCharacter(const Json& p, size_t i, std::string* err, bool meshes) {
    const Json& chars = p["characters"];
    if (i >= chars.k.size()) return false;
    Character c; std::string e;
    if (meshes) { if (!buildCharacter(chars.a[i], c, &e)) { if (err) *err = "人物 " + chars.k[i] + "：" + e; return false; } }
    else {            // 只要身高與武器長度
        c.shape = parseBody(chars.a[i]["body"]); c.sk.build(c.shape); c.radius = 0.2f * c.sk.height;
        const Json& ws = chars.a[i]["weapons"];
        for (size_t k = 0; k < ws.size(); k++) if (ws[k].str("hand", "R") != "L") { Mesh tmp; buildProp(ws[k], tmp, &c.weaponInfo); c.weapon = ws[k].str("type", ""); break; }
    }
    c.name = chars.k[i];
    characters.push_back(std::move(c)); characterNames.push_back(chars.k[i]);
    return true;
}
bool GameDef::build(const Json& p, const WorldRecipe* recipe, std::string* err, bool meshes, bool keepCharacters) {
    {
        std::vector<Character> cs; std::vector<std::string> ns;
        if (keepCharacters) { cs = std::move(characters); ns = std::move(characterNames); }
        *this = GameDef();
        characters = std::move(cs); characterNames = std::move(ns);
    }
    pack = p;
    title = p.str("title", "mooso game"); mode = p.str("mode", "action");
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    // 人物
    for (size_t i = characters.size(); i < p["characters"].k.size(); i++) if (!addCharacter(p, i, err, meshes)) return false;
    if (characters.empty()) return fail("遊戲包裡沒有 characters");
    // 子彈
    const Json& pj = p["projectiles"];
    for (size_t i = 0; i < pj.size(); i++) {
        const Json& q = pj[i]; SimProj s;
        s.name = q.str("name", "shot"); s.speed = q.f("speed", s.speed); s.gravity = q.f("gravity", 0); s.life = q.f("life", 2); s.radius = q.f("radius", 0.2f); s.damage = q.f("damage", 12); s.knock = q.f("knock", 2);
        s.launch = q.f("launch", 0); s.spread = q.f("spread", 0); s.flags = hitFlags(q["flags"]); s.pierce = q.i("pierce", 0); s.count = q.i("count", 1); s.hitscan = q.boolean("hitscan", false);
        sim.proj.push_back(s);
    }
    auto projByName = [&](const std::string& n) { for (size_t i = 0; i < sim.proj.size(); i++) if (sim.proj[i].name == n) return (int)i; return -1; };
    sim.tickRate = p.i("tickRate", 30); sim.engage = p.i("engage", 4);
    // 角色原型
    const Json& as = p["archetypes"];
    if (as.size() == 0) return fail("遊戲包裡沒有 archetypes");
    for (size_t i = 0; i < as.size(); i++) {
        const Json& q = as[i];
        SimArch a; Arch va;
        a.name = q.str("name", "arch"); a.character = q.str("character", characterNames[0]); a.style = q.str("style", "sword");
        va.character = findName(characterNames, a.character);
        if (va.character < 0) return fail("原型 " + a.name + "：沒有人物 " + a.character);
        const Character& ch = characters[va.character];
        // 動作庫：內建的那一份，加上遊戲包裡同名的改寫
        std::string mkey = a.style + "|" + q.str("motions", a.style);
        va.motion = findName(motionKeys, mkey);
        if (va.motion < 0) {
            MotionSet ms; std::string e;
            Json base = Json::parse(builtinMotions(a.style), &e);
            if (!bakeMotionSet(base, ms, &e)) return fail("內建動作 " + a.style + "：" + e);
            const Json& extra = p["motions"][q.str("motions", a.style).c_str()];
            if (extra.isObj()) {
                Json merged = extra;                        // 自訂的動作也看得到內建的姿勢
                Json poses = base["poses"];
                for (size_t k = 0; k < extra["poses"].k.size(); k++) poses.set(extra["poses"].k[k], extra["poses"].a[k]);
                merged.set("poses", poses);
                if (!bakeMotionSet(merged, ms, &e)) return fail("動作 " + q.str("motions", a.style) + "：" + e);
            }
            motions.push_back(ms); motionKeys.push_back(mkey);
            va.motion = (int)motions.size() - 1;
        }
        const MotionSet& ms = motions[va.motion];
        a.hero = q.boolean("hero", false); a.shooter = q.boolean("shooter", false); a.team = (u8)q.i("team", a.hero ? 0 : 1);
        a.height = ch.sk.height; a.radius = q.f("radius", mmax(ch.radius, 0.3f));
        a.hp = q.f("hp", a.hero ? 400.0f : 30.0f); a.walk = q.f("walk", 1.4f); a.run = q.f("run", a.hero ? 6.0f : 3.4f); a.sprint = q.f("sprint", a.run * 1.45f); a.jump = q.f("jump", 7.5f); a.mass = q.f("mass", 1);
        a.sight = q.f("sight", 34); a.attackEvery = q.f("attackEvery", 2.6f); a.guardChance = q.f("guardChance", 0); a.fleeBelow = q.f("fleeBelow", 0); a.shoutChance = q.f("shoutChance", 0.05f);
        a.leapChance = q.f("leapChance", 0); a.keepAway = q.f("keepAway", 0); a.score = q.i("score", 1);
        va.weaponReach = ch.weaponInfo.reach;
        a.attackRange = q.f("attackRange", va.weaponReach + 0.7f);
        if (q.has("trail")) va.trail = rgb2lin(q["trail"].color()) * 2.2f;
        va.trailOn = q.boolean("trailOn", a.hero);
        for (int k = 0; k < CL_COUNT; k++) { a.clip[k] = ms.index(CLIP_SLOT_NAME[k]); a.clipLen[k] = a.clip[k] >= 0 ? ms.clips[a.clip[k]].duration : 0.5f; }
        // 招式：從動作的事件自動產生命中判定，遊戲包可以改數值
        std::vector<std::string> made; std::vector<int> madeIdx;
        const Json& ov = q["moves"];
        std::string moveErr;
        std::function<int(const std::string&)> mk = [&](const std::string& cn) -> int {
            if (cn.empty()) return -1;
            int at = findName(made, cn);
            if (at >= 0) return madeIdx[at];
            int ci = ms.index(cn);
            if (ci < 0) { moveErr = "原型 " + a.name + "：動作庫 " + a.style + " 裡沒有 " + cn; return -1; }
            const Clip& c = ms.clips[ci];
            const Json& o = ov[cn.c_str()];
            SimMove m; m.name = a.name + ":" + cn; m.clip = ci; m.duration = c.duration; m.cancel = c.duration * 0.75f;
            f32 baseReach = va.weaponReach + 0.5f * a.height * 0.6f + 0.35f;
            for (auto& e : c.events) {
                if (e.name == "cancel") m.cancel = e.t;
                else if (e.name == "fire") m.fire.push_back(e.t);
                else if (e.name == "hit") { SimHit h; h.t0 = e.t; h.t1 = e.v[0] > e.t ? e.v[0] : e.t + 0.1f; h.az = e.v[1]; h.arc = e.v[2] > 0 ? e.v[2] : 120; h.reach = baseReach; m.hits.push_back(h); }
            }
            m.cancel = o.f("cancel", m.cancel); m.armor = o.f("armor", 0);
            int pidx = o.has("projectile") ? projByName(o["projectile"].str()) : -1;
            if (o.has("projectile") && pidx < 0) { moveErr = "原型 " + a.name + " 的 " + cn + "：沒有子彈 " + o["projectile"].str(); return -1; }
            m.proj = pidx;
            bool wave = o.boolean("shockwave", false);        // 每一下都放出一道衝擊波（子彈），而不是近身判定
            for (size_t hi = 0; hi < m.hits.size(); hi++) {
                SimHit& h = m.hits[hi];
                const Json& oh = o["hits"][hi];
                auto num = [&](const char* k, f32 d) { return oh.has(k) ? oh[k].f(d) : o.has(k) ? o[k].f(d) : d; };
                h.damage = num("damage", a.hero ? 14.0f : 6.0f); h.knock = num("knock", 2.5f); h.launch = num("launch", 0); h.reach = num("reach", h.reach); h.arc = num("arc", h.arc); h.az = num("az", h.az);
                h.flags = oh.has("flags") ? hitFlags(oh["flags"]) : hitFlags(o["flags"]);
                if (h.launch > 0) h.flags |= HF_LAUNCH;
                if (wave && pidx >= 0) h.proj = pidx;
            }
            if (pidx >= 0 && m.fire.empty() && !wave) for (auto& h : m.hits) { m.fire.push_back(h.t0); }
            if (pidx >= 0 && !wave && !m.fire.empty() && !o.boolean("melee", false)) m.hits.clear();
            int n = (int)mceil(c.duration * sim.tickRate) + 1;
            // 根運動取到公釐（弧度取到千分之一）：規則寫成 JSON 再讀回來要完全一樣，伺服器與 match.wasm 才會跑出同樣的結果
            auto q3 = [](f32 v) { return (f32)((f64)(i64)(v * 1000.0f + (v < 0 ? -0.5f : 0.5f)) / 1000.0); };
            for (int t = 0; t < n; t++) { f32 r[4]; c.rootAt(mmin((f32)t / sim.tickRate, c.duration), r); m.root.push_back(q3(r[0] * a.height)); m.root.push_back(q3(r[1] * a.height)); m.root.push_back(q3(r[2] * a.height)); m.root.push_back(q3(r[3] * DEG)); }
            sim.moves.push_back(m);
            int idx = (int)sim.moves.size() - 1;
            made.push_back(cn); madeIdx.push_back(idx);
            if (o.has("next")) { int nx = mk(o["next"].str()); sim.moves[idx].next = nx; }
            return idx;
        };
        auto list = [&](const char* key, std::vector<int>& out, const std::vector<std::string>& dflt) {
            if (q.has(key)) { for (size_t k = 0; k < q[key].size(); k++) { int m = mk(q[key][k].str()); if (m >= 0) out.push_back(m); } }
            else for (auto& n : dflt) if (ms.index(n) >= 0) { int m = mk(n); if (m >= 0) out.push_back(m); }
        };
        bool melee = ms.index("light1") >= 0;
        if (a.hero) {
            list("light", a.light, a.shooter ? std::vector<std::string>{"melee"} : std::vector<std::string>{"light1", "light2", "light3", "light4", "light5", "light6"});
            list("heavy", a.heavy, a.shooter ? std::vector<std::string>{} : std::vector<std::string>{"heavy1", "heavy2", "heavy3", "heavy4"});
            a.dash = mk(q.str("dash", ms.index("dash_attack") >= 0 ? "dash_attack" : "")); a.jumpAtk = mk(q.str("jumpAttack", ms.index("jump_attack") >= 0 ? "jump_attack" : "")); a.special = mk(q.str("special", ""));
        } else {
            list("ai", a.aiMoves, melee ? std::vector<std::string>{"light1", "light2"} : std::vector<std::string>{"shoot"});
            a.leapMove = mk(q.str("leap", ""));
        }
        if (!moveErr.empty()) return fail(moveErr);
        const Json& ws = q["weapons"];
        for (size_t k = 0; k < ws.size(); k++) {
            SimWeapon w; w.name = ws[k].str("name", "gun"); w.proj = projByName(ws[k].str("projectile", ""));
            if (w.proj < 0) return fail("原型 " + a.name + " 的武器 " + w.name + "：沒有子彈 " + ws[k].str("projectile", ""));
            w.rate = ws[k].f("rate", 8); w.reload = ws[k].f("reload", 1.5f); w.recoil = ws[k].f("recoil", 1.2f); w.mag = ws[k].i("mag", 30); w.automatic = ws[k].boolean("auto", true);
            a.weapons.push_back(w);
        }
        sim.arch.push_back(a); arch.push_back(va);
    }
    auto archByName = [&](const std::string& n) { for (size_t i = 0; i < sim.arch.size(); i++) if (sim.arch[i].name == n) return (int)i; return -1; };
    const Json& sp = p["spawns"];
    for (size_t i = 0; i < sp.size(); i++) {
        SimSpawn s; s.arch = archByName(sp[i].str("archetype", ""));
        if (s.arch < 0) return fail("spawns[" + std::to_string(i) + "]：沒有原型 " + sp[i].str("archetype", ""));
        s.radius = sp[i].f("radius", 12); s.count = sp[i].i("count", 20); s.interval = sp[i].f("interval", 0.15f); s.start = sp[i].f("start", 0); s.maxAlive = sp[i].i("maxAlive", 80); s.wave = sp[i].i("wave", 0);
        if (sp[i].has("marker")) {            // 地圖上每一個這個數字的位置各出一批
            std::string mk = sp[i]["marker"].str(); int n = 0;
            if (!sp[i].has("radius")) s.radius = 1.2f;
            if (recipe) for (auto& m : recipe->markers) if (!mk.empty() && m.c == mk[0]) { s.x = m.x; s.z = m.z; sim.spawns.push_back(s); n++; }
            if (!n) return fail("spawns[" + std::to_string(i) + "]：地圖上沒有標記 " + mk);
        } else { s.x = sp[i]["at"][0].num(); s.z = sp[i]["at"][1].num(); sim.spawns.push_back(s); }
    }
    const Json& ob = p["objective"];
    sim.objective = ob.str("type", "defeat"); sim.goal = ob.i("goal", 100); sim.timeLimit = ob.f("timeLimit", 0); sim.bounds = p.f("bounds", 0);
    playerArch = archByName(p["player"].str("archetype", ""));
    if (playerArch < 0) for (size_t i = 0; i < sim.arch.size(); i++) if (sim.arch[i].hero) { playerArch = (int)i; break; }
    if (playerArch < 0) return fail("沒有玩家可以用的原型（至少一個 \"hero\": true）");
    if (p["player"].has("at")) { spawnX = p["player"]["at"][0].num(); spawnZ = p["player"]["at"][1].num(); }
    else if (recipe) { spawnX = recipe->spawn.x; spawnZ = recipe->spawn.z; }
    if (p["player"].has("marker") && recipe) for (auto& m : recipe->markers) if (m.c == p["player"]["marker"].str()[0]) { spawnX = m.x; spawnZ = m.z; }
    spawnYaw = p["player"].f("yaw", 0) * DEG;
    const Json& cm = p["camera"];
    bool sh = sim.arch[playerArch].shooter;
    camMode = cm.str("mode", sh ? "shoulder" : "third"); camDist = cm.f("distance", sh ? 2.7f : 6.5f); camHeight = cm.f("height", sh ? 0.92f : 0.95f); camFov = cm.f("fov", sh ? 68.0f : 60.0f); camSide = cm.f("side", sh ? 0.55f : 0.0f);
    // 手電筒：true，或 {"power": 30, "range": 30, "color": "#fff3e0", "spread": 0.6}
    const Json& fl = p["flashlight"];
    flashlight = fl.isObj() ? fl.boolean("on", true) : p.boolean("flashlight", false);
    if (fl.isObj()) { flashPower = fl.f("power", flashPower); flashRange = fl.f("range", flashRange); flashSpread = mclamp(fl.f("spread", flashSpread), 0.15f, 1.2f); if (fl.has("color")) flashColor = rgb2lin(fl["color"].color()); }
    return true;
}

}  // namespace mo
