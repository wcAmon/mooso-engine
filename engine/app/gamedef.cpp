// 遊戲包 → 規則（GameDef）。不碰繪圖，伺服器與測試也用這一份。
#include "game.h"

namespace mo {
namespace {
u8 hitFlags(const Json& j) {
    u8 f = 0;
    for (size_t i = 0; i < j.size(); i++) {
        const std::string& s = j[i].str();
        if (s == "guardBreak") f |= HF_GUARD_BREAK; else if (s == "launch") f |= HF_LAUNCH; else if (s == "knockdown") f |= HF_KNOCKDOWN; else if (s == "pull") f |= HF_PULL; else if (s == "heavy") f |= HF_HEAVY;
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
        s.ground = q.boolean("ground", false); s.tall = q.f("tall", 0); s.height = q.f("height", -1); s.interval = q.f("interval", 0); s.rehit = q.f("rehit", 0); s.turns = q.f("turns", 1); s.far = q.f("far", 6);
        { std::string pt = q.str("path", "straight"); s.path = pt == "orbit" ? 1 : pt == "boomerang" ? 2 : 0; if (s.path && !q.has("pierce")) s.pierce = 120; if (s.path && !q.has("rehit")) s.rehit = 0.25f; }
        if (q["blast"].isObj()) { const Json& b = q["blast"]; s.blastR = b.f("radius", 4); s.blastDamage = b.f("damage", 20); s.blastKnock = b.f("knock", 4); s.blastLaunch = b.f("launch", 0); s.blastFlags = hitFlags(b["flags"]); }
        ProjLook pl; std::string lk = q.str("look", s.ground ? "spikes" : s.path ? "disc" : (s.interval > 0 && s.speed <= 0) ? "rain" : "beam");
        static const char* const LOOKS[] = {"beam", "lance", "crescent", "arrow", "knife", "spikes", "pillars", "disc", "rain", "phoenix", "gale"};
        pl.look = -1; for (int k = 0; k < 11; k++) if (lk == LOOKS[k]) pl.look = k;
        if (pl.look < 0) return fail("子彈 " + s.name + "：沒有這種外觀 " + lk + "（beam lance crescent arrow knife spikes pillars disc rain phoenix gale）");
        pl.size = q.f("size", 1); pl.tilt = q.f("tilt", 0) * DEG; if (q.has("color")) pl.color = rgb2lin(q["color"].color()) * q.f("glow", 6.0f);
        proj.push_back(pl);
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
            // 鍛造過的全身動作（forge.json）：規格的雜湊對得上才用；伺服器只跑規則，不需要
            const Json& fg = p["forge"]["sets"][mkey.c_str()];
            if (meshes && fg.isObj()) for (auto& c : ms.clips) {
                const Json& fe = fg[c.name.c_str()];
                std::vector<u8> bytes;
                if (fe.isObj() && fe.str("h", "") == hex64(c.hash) && unbase64(fe.str("d", ""), bytes)) unpackPoseKeys(bytes.data(), bytes.size(), c.frames.size(), c.baked);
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
        a.guardNear = q.f("guardNear", 0); a.scare = q.f("scare", 0); a.regen = q.f("regen", 0); a.regenDelay = q.f("regenDelay", 4); a.aimReach = q.f("aimReach", 4.5f); a.ring = q.f("ring", 0);
        va.label = q.str("label", a.name); va.role = q.str("role", ""); va.tip = q.str("tip", "");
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
            m.cancel = o.f("cancel", m.cancel); m.armor = o.f("armor", q.f("armor", 0));
            // 遊戲包可以再加判定（不靠動作的 hit 事件）：hits 比動作裡的多，多出來的要自己寫 "t": [從, 到]
            for (size_t hi = m.hits.size(); hi < o["hits"].size(); hi++) { SimHit h; h.reach = baseReach; h.t0 = o["hits"][hi]["t"][0].f(0); h.t1 = o["hits"][hi]["t"][1].f(h.t0 + 0.1f); m.hits.push_back(h); }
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
                if (oh["t"].isArr()) { h.t0 = oh["t"][0].f(h.t0); h.t1 = oh["t"][1].f(h.t1); }
                h.burst = oh.f("burst", 0); h.fwd = oh.f("fwd", 0); h.path = oh.f("path", 0);
                if (wave && pidx >= 0) h.proj = pidx;
            }
            if (pidx >= 0 && m.fire.empty() && !wave) for (auto& h : m.hits) { m.fire.push_back(h.t0); }
            if (pidx >= 0 && !wave && !m.fire.empty() && !o.boolean("melee", false)) m.hits.clear();
            int n = (int)mceil(c.duration * sim.tickRate) + 1;
            // 根運動取到公釐（弧度取到千分之一）：規則寫成 JSON 再讀回來要完全一樣，伺服器與 match.wasm 才會跑出同樣的結果
            auto q3 = [](f32 v) { return (f32)((f64)(i64)(v * 1000.0f + (v < 0 ? -0.5f : 0.5f)) / 1000.0); };
            auto ease = [](f32 x) { x = mclamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
            for (int t = 0; t < n; t++) {
                f32 r[4], tt = mmin((f32)t / sim.tickRate, c.duration); c.rootAt(tt, r);
                f32 fwd = r[0] * a.height, up = r[2] * a.height;
                // 遊戲另外加的位移：dash [[從, 到, 公尺]] 往前送、hop [起, 落, 高] 騰空
                for (size_t k = 0; k < o["dash"].size(); k++) { const Json& d = o["dash"][k]; fwd += d[2].f() * ease((tt - d[0].f()) / mmax(d[1].f() - d[0].f(), 1e-3f)); }
                if (o["hop"].isArr()) { f32 u = (tt - o["hop"][0].f()) / mmax(o["hop"][1].f() - o["hop"][0].f(), 1e-3f); if (u > 0 && u < 1) up += o["hop"][2].f() * msin(PI * u); }
                m.root.push_back(q3(fwd)); m.root.push_back(q3(r[1] * a.height)); m.root.push_back(q3(up)); m.root.push_back(q3(r[3] * DEG));
            }
            if (o["safe"].isArr()) { m.safe0 = o["safe"][0].f(); m.safe1 = o["safe"][1].f(); }
            m.back = o.boolean("back", false);
            if (o["grab"].isObj()) { const Json& g = o["grab"]; m.grab0 = g["t"][0].f(0.2f); m.grab1 = g["t"][1].f(m.grab0 + 0.15f); m.grabSlam = g.f("slam", m.grab1 + 0.4f); m.grabDamage = g.f("damage", 60); m.grabReach = g.f("reach", 2.0f); m.grabNear = g.f("near", 0); m.grabRadius = g.f("radius", 2.2f); }
            if (o["warp"].isObj()) { const Json& w = o["warp"]; m.warpT = w.f("t", 0.15f); m.warpReach = w.f("reach", 7); m.warpCone = w.f("cone", 70) * DEG; m.warpGap = w.f("gap", 0.9f); m.warpFar = w.f("far", 3); }
            for (size_t k = 0; k < o["shots"].size(); k++) {
                const Json& sq = o["shots"][k]; SimEmit em;
                em.proj = projByName(sq.str("projectile", ""));
                if (em.proj < 0) { moveErr = "原型 " + a.name + " 的 " + cn + "：shots 裡沒有子彈 " + sq.str("projectile", ""); return -1; }
                em.t = sq.f("t", 0.2f); em.az = sq.f("az", 0); em.fan = sq.f("fan", 0); em.pitch = sq.f("pitch", 0); em.side = sq.f("side", 0); em.fwd = sq.f("fwd", 0.6f); em.count = sq.i("n", 1);
                m.emits.push_back(em);
            }
            if (m.emits.size() > 32 || m.hits.size() > 32) { moveErr = "原型 " + a.name + " 的 " + cn + "：一招最多 32 個判定、32 次發射"; return -1; }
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
    if (sim.objective != "defeat" && sim.objective != "survive" && sim.objective != "clear" && sim.objective != "endless") return fail("objective.type 只能是 defeat、survive、clear、endless");
    sim.revive = p["player"].boolean("revive", false);
    jumpSprint = p["controls"].boolean("jumpSprint", false);
    // 可以選的角色：player.choices 列出原型的名字；不寫就是全部的 hero
    if (p["player"]["choices"].isArr()) { for (size_t i = 0; i < p["player"]["choices"].size(); i++) { int k = archByName(p["player"]["choices"][i].str()); if (k < 0 || !sim.arch[k].hero) return fail("player.choices：沒有可以玩的原型 " + p["player"]["choices"][i].str()); heroes.push_back(k); } }
    else for (size_t i = 0; i < sim.arch.size(); i++) if (sim.arch[i].hero) heroes.push_back((int)i);
    playerArch = archByName(p["player"].str("archetype", ""));
    if (playerArch < 0 && !heroes.empty()) playerArch = heroes[0];
    if (playerArch < 0) for (size_t i = 0; i < sim.arch.size(); i++) if (sim.arch[i].hero) { playerArch = (int)i; break; }
    if (playerArch < 0) return fail("沒有玩家可以用的原型（至少一個 \"hero\": true）");
    if (p["player"].has("at")) { spawnX = p["player"]["at"][0].num(); spawnZ = p["player"]["at"][1].num(); }
    else if (recipe) { spawnX = recipe->spawn.x; spawnZ = recipe->spawn.z; }
    if (p["player"].has("marker") && recipe) for (auto& m : recipe->markers) if (m.c == p["player"]["marker"].str()[0]) { spawnX = m.x; spawnZ = m.z; }
    spawnYaw = p["player"].f("yaw", 0) * DEG;
    const Json& cm = p["camera"];
    bool sh = sim.arch[playerArch].shooter;
    camMode = cm.str("mode", sh ? "shoulder" : "third"); camDist = cm.f("distance", sh ? 2.7f : 6.5f); camHeight = cm.f("height", sh ? 0.92f : 0.95f); camFov = cm.f("fov", sh ? 68.0f : 60.0f); camSide = cm.f("side", sh ? 0.55f : 0.0f);
    if (cm.has("pitch")) camPitch0 = -cm.f("pitch", 12.6f) * DEG;
    camFollow = mclamp(cm.f("follow", 0), 0.0f, 60.0f); camLead = mclamp(cm.f("lead", 0), 0.0f, 3.0f); camRushFov = mclamp(cm.f("rushFov", 0), 0.0f, 30.0f);
    // 手電筒：true，或 {"power": 30, "range": 30, "color": "#fff3e0", "spread": 0.6}
    const Json& fl = p["flashlight"];
    flashlight = fl.isObj() ? fl.boolean("on", true) : p.boolean("flashlight", false);
    if (fl.isObj()) { flashPower = fl.f("power", flashPower); flashRange = fl.f("range", flashRange); flashSpread = mclamp(fl.f("spread", flashSpread), 0.15f, 1.2f); if (fl.has("color")) flashColor = rgb2lin(fl["color"].color()); }
    return true;
}

}  // namespace mo
