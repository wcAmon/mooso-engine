// 不需要顯示卡的測試：編解碼往返、模擬的確定性、遊戲包的規則部分。
// 用法：mooso-tests <範例資料夾>（裡面要有 action/game.json 與 shooter/game.json）
#include <stdio.h>
#include <string.h>
#include <chrono>

#include "../engine/app/game.h"
#include "../engine/core/noise.h"
#include "../engine/gen/poly.h"
#include "../engine/gen/props.h"

using namespace mo;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("  失敗 %s:%d  %s  ", __FILE__, __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); } } while (0)
static double ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static bool sameNode(const NodeData& a, const NodeData& b, f32 size) {
    if (a.level != b.level || a.nx != b.nx || a.nz != b.nz || a.h != b.h || a.col != b.col || a.slope != b.slope) return false;
    if (memcmp(a.zoneW, b.zoneW, 8) || a.inst.size() != b.inst.size() || a.boxes.size() != b.boxes.size() || a.lights.size() != b.lights.size()) return false;
    f32 tol = size / 65535.0f * 0.6f + 1e-4f;
    for (size_t i = 0; i < a.inst.size(); i++) {
        const NodeInst& p = a.inst[i]; const NodeInst& q = b.inst[i];
        if (p.prop != q.prop || p.cls != q.cls || p.seed != q.seed || p.y != q.y) return false;
        if (mabs(p.x - q.x) > tol || mabs(p.z - q.z) > tol || mabs(p.scale - q.scale) > 1e-3f || mabs(mwrapPi(p.yaw - q.yaw)) > 0.03f) return false;
    }
    for (size_t i = 0; i < a.boxes.size(); i++) if (memcmp(&a.boxes[i].lo, &b.boxes[i].lo, sizeof(Vec3) * 2) || a.boxes[i].flags != b.boxes[i].flags || a.boxes[i].kind != b.boxes[i].kind) return false;
    for (size_t i = 0; i < a.lights.size(); i++) if (memcmp(&a.lights[i].pos, &b.lights[i].pos, sizeof(Vec3)) || a.lights[i].range != b.lights[i].range) return false;
    return true;
}

static void testWorld(const Json& pack, const char* name) {
    printf("[世界編解碼] %s\n", name);
    WorldRecipe r; std::string err;
    CHECK(r.load(pack["world"], &err), "%s", err.c_str());
    size_t raw = 0, packed = 0; int n = 0; double tEnc = 0, tDec = 0, tGen = 0;
    std::vector<u8> bytes;
    for (int level = 0; level < r.levels; level += 2) for (i32 nz = -2; nz <= 2; nz++) for (i32 nx = -2; nx <= 2; nx++) {
        NodeData a, b;
        double t0 = ms(); r.generate(level, nx, nz, a); double t1 = ms();
        encodeNode(a, bytes); double t2 = ms();
        bool ok = decodeNode(bytes.data(), bytes.size(), b); double t3 = ms();
        tGen += t1 - t0; tEnc += t2 - t1; tDec += t3 - t2;
        CHECK(ok, "解不開 level %d (%d,%d)", level, nx, nz);
        if (ok) CHECK(sameNode(a, b, (f32)r.nodeSize(level)), "解回來不一樣 level %d (%d,%d)", level, nx, nz);
        raw += a.h.size() * 2 + a.col.size() + a.slope.size() + a.inst.size() * 24 + a.boxes.size() * 33 + a.lights.size() * 48 + 24;
        packed += bytes.size(); n++;
        // 截斷的資料不能當掉
        NodeData c; decodeNode(bytes.data(), bytes.size() / 2, c); decodeNode(bytes.data(), 10, c);
    }
    printf("  %d 塊：原本平均 %.1f KB → 壓過 %.1f KB（%.0f%%）；生成 %.2f ms、編碼 %.2f ms、解碼 %.2f ms／塊\n", n, raw / 1024.0 / n, packed / 1024.0 / n, 100.0 * packed / raw, tGen / n, tEnc / n, tDec / n);
    // 表頭往返
    WorldRecipe h; CHECK(h.loadHeader(r.header(), &err), "%s", err.c_str());
    CHECK(h.props.size() == r.props.size() && h.zones.size() == r.zones.size() && h.chunk == r.chunk && h.levels == r.levels, "表頭內容不一致");
}

struct Run { u32 hash = 0; int kills = 0, alive = 0; bool won = false, lost = false; f32 hp = 0; double msPerTick = 0; size_t snapBytes = 0; int ents = 0; };
static u32 mix(u32 h, u32 v) { h ^= v + 0x9e3779b9u + (h << 6) + (h >> 2); return h; }
static u32 fbits(f32 f) { u32 u; memcpy(&u, &f, 4); return u; }

// 沒有畫面，只跑規則：玩家照固定的腳本按鍵，看每一步的狀態
static Run simulate(const GameDef& def, const WorldRecipe& recipe, int ticks, bool viaJson) {
    SimDef copy;
    const SimDef* d = &def.sim;
    if (viaJson) { Json j = Json::parse(def.sim.toJson().dump()); copy.fromJson(j); d = &copy; }
    Solids solids; solids.chunk = recipe.chunk;
    std::vector<PropInfo> infos(recipe.props.size()); std::vector<char> have(recipe.props.size(), 0);
    auto info = [&](int i) -> const PropInfo* {
        if (i < 0 || i >= (int)infos.size()) return nullptr;
        if (!have[i]) { Mesh tmp; buildProp(recipe.props[i], tmp, &infos[i]); have[i] = 1; }
        return &infos[i];
    };
    i32 cx = (i32)mfloor((f32)(def.spawnX / recipe.chunk)), cz = (i32)mfloor((f32)(def.spawnZ / recipe.chunk));
    for (i32 z = -2; z <= 2; z++) for (i32 x = -2; x <= 2; x++) { NodeData n; recipe.generate(0, cx + x, cz + z, n); solids.add(n, info); }
    Sim sim; sim.init(d, &solids, 777);
    sim.ground = [&](f64 x, f64 z) { return recipe.height(x, z); };
    sim.addPlayer(def.playerArch, def.spawnX, def.spawnZ, def.spawnYaw);
    Run r; Snapshot snap; std::vector<u8> bytes;
    double t0 = ms();
    for (int t = 0; t < ticks; t++) {
        Input in;
        const Ent& me = sim.ents[sim.players[0]];
        // 腳本：往最近的敵人走，固定節奏出招／開火
        f64 best = 1e18; const Ent* tg = nullptr;
        for (auto& e : sim.ents) if (e.used && !e.player && e.state != S_DEAD) { f64 dd = (e.x - me.x) * (e.x - me.x) + (e.z - me.z) * (e.z - me.z); if (dd < best) { best = dd; tg = &e; } }
        if (tg) { f32 yaw = matan2((f32)(tg->x - me.x), -(f32)(tg->z - me.z)); in.yaw = yaw; f32 dist = msqrt((f32)best); if (dist > 2.2f) { in.mx = msin(yaw); in.mz = -mcos(yaw); } }
        if (t % 9 == 0) in.pressed |= BTN_LIGHT;
        if (t % 45 == 30) in.pressed |= BTN_HEAVY;
        if (t % 4 == 0) in.held |= BTN_FIRE;
        if (t % 200 == 199) in.pressed |= BTN_RELOAD;
        sim.step(&in, 1);
        for (auto& e : sim.ents) if (e.used) { r.hash = mix(r.hash, (u32)(i32)(e.x * 1000)); r.hash = mix(r.hash, (u32)(i32)(e.z * 1000)); r.hash = mix(r.hash, fbits(e.hp)); r.hash = mix(r.hash, e.state); }
        if (t == ticks / 2) {
            takeSnapshot(sim, 0, snap); encodeSnapshot(snap, bytes); r.snapBytes = bytes.size(); r.ents = (int)snap.ents.size();
            Snapshot back; bool ok = decodeSnapshot(bytes.data(), bytes.size(), back);
            CHECK(ok && back.ents.size() == snap.ents.size() && back.kills == snap.kills && back.playerId == snap.playerId, "快照解不回來");
            if (ok && !snap.ents.empty()) CHECK(mabs((f32)(back.ents[0].x - snap.ents[0].x)) < 0.011f && back.ents[0].clip == snap.ents[0].clip, "快照的位置或動作不對");
            Snapshot junk; decodeSnapshot(bytes.data(), bytes.size() / 3, junk);
        }
    }
    r.msPerTick = (ms() - t0) / ticks;
    r.kills = sim.kills; r.alive = sim.alive; r.won = sim.won; r.lost = sim.lost; r.hp = sim.ents[sim.players[0]].hp;
    return r;
}

static void testGame(const std::string& path, const char* name, int ticks) {
    printf("[遊戲規則] %s\n", name);
    std::string text, err;
    if (!readFile(path, text)) { CHECK(false, "讀不到 %s", path.c_str()); return; }
    Json pack = Json::parse(text, &err);
    CHECK(err.empty(), "%s", err.c_str());
    testWorld(pack, name);
    WorldRecipe recipe; recipe.load(pack["world"], &err);
    GameDef def;
    double t0 = ms();
    CHECK(def.build(pack, &recipe, &err, false), "%s", err.c_str());
    printf("  規則建好 %.0f ms：%zu 種角色、%zu 招、%zu 種子彈、%zu 個出生點；規則 JSON %zu 位元組\n", ms() - t0, def.sim.arch.size(), def.sim.moves.size(), def.sim.proj.size(), def.sim.spawns.size(), def.sim.toJson().dump().size());
    Run a = simulate(def, recipe, ticks, false), b = simulate(def, recipe, ticks, false), c = simulate(def, recipe, ticks, true);
    CHECK(a.hash == b.hash, "同樣的輸入跑兩次結果不同（%08x / %08x）", a.hash, b.hash);
    CHECK(a.hash == c.hash, "規則經 JSON 往返後結果不同（%08x / %08x）", a.hash, c.hash);
    CHECK(a.kills > 0, "腳本一個敵人都沒打倒");
    printf("  %d 步：擊破 %d、場上 %d、玩家血量 %.0f、%s；每步 %.3f ms；快照 %d 個角色 %zu 位元組\n", ticks, a.kills, a.alive, a.hp, a.won ? "勝利" : a.lost ? "失敗" : "進行中", a.msPerTick, a.ents, a.snapBytes);
}

// 連段：沒有敵兵，照人的速度按「輕×k 再按重（可以追加的再按重）」，看實際出了哪些招式。
// 也檢查新規則：範圍爆發、抓摔、閃到背後、飛行物（穿透只打一次、會回來的、留在原地的）。
static std::vector<std::string> playKeys(const GameDef& def, int arch, const std::string& keys, int gap, int tail) {
    SimDef d = def.sim; d.spawns.clear();
    Sim sim; sim.init(&d, nullptr, 5);
    sim.addPlayer(arch, 0, 0, 0);
    std::vector<std::string> seen; int last = -1; u16 lastSerial = 0xffff;
    int total = (int)keys.size() * gap + tail;
    for (int t = 0; t < total; t++) {
        Input in;
        if (t % gap == 0 && t / gap < (int)keys.size()) in.pressed = keys[t / gap] == 'L' ? BTN_LIGHT : BTN_HEAVY;
        sim.step(&in, 1);
        const Ent& me = sim.ents[sim.players[0]];
        if (me.state == S_ATTACK && (me.move != last || me.serial != lastSerial)) { last = me.move; lastSerial = me.serial; std::string n = d.moves[me.move].name; seen.push_back(n.substr(n.find(':') + 1)); }
    }
    return seen;
}
static void testMusou(const std::string& path) {
    printf("[連段與新規則] musou\n");
    std::string text, err;
    if (!readFile(path, text)) { CHECK(false, "讀不到 %s", path.c_str()); return; }
    Json pack = Json::parse(text, &err);
    WorldRecipe recipe; recipe.load(pack["world"], &err);
    GameDef def;
    CHECK(def.build(pack, &recipe, &err, false), "%s", err.c_str());
    CHECK(def.heroes.size() == 5, "應該有五位可以選的武將，實際 %zu", def.heroes.size());
    CHECK(def.camFollow == 9 && mabs(def.camPitch0 + 19 * DEG) < 1e-4f && def.camLead == 0.5f && def.camRushFov == 7, "鏡頭設定（pitch／follow／lead／rushFov）沒有讀進來（follow %.1f、pitch %.3f）", def.camFollow, def.camPitch0);
    {   // 戰場裡要有草：出生點那一塊地上，整平範圍內的草
        NodeData nd; recipe.generate(0, 0, 0, nd);
        int grass = 0;
        for (auto& in : nd.inst) if (recipe.props[in.prop].str("type", "") == "grass" && in.x < 28 && in.z < 28) grass++;
        CHECK(grass > 150, "戰場裡的草太少（%d 叢）", grass);
    }
    auto join = [](const std::vector<std::string>& v) { std::string o; for (auto& x : v) { if (!o.empty()) o += " "; o += x; } return o; };
    for (int hi : def.heroes) {
        const SimArch& a = def.sim.arch[hi];
        CHECK(a.light.size() == 6 && a.heavy.size() == 6, "%s 應該有 6 段輕攻擊、6 種重攻擊", a.name.c_str());
        for (int k = 0; k < 6; k++) {
            std::string keys(k, 'L'), want;
            for (int i = 0; i < k; i++) want += "n" + std::to_string(i + 1) + " ";
            keys += "R"; want += "c" + std::to_string(k + 1);
            if (k == 2 || k == 5) { keys += "RR"; want += " c" + std::to_string(k + 1) + "b c" + std::to_string(k + 1) + "c"; }
            std::string got = join(playKeys(def, hi, keys, 9, 150));
            CHECK(got == want, "%s 按 %s：應該是「%s」，實際「%s」", a.name.c_str(), keys.c_str(), want.c_str(), got.c_str());
        }
        std::string got = join(playKeys(def, hi, "LLLLLLLLLL", 12, 120));       // 打完六下從頭再來
        CHECK(got.rfind("n1 n2 n3 n4 n5 n6 n1", 0) == 0, "%s 連按輕攻擊：實際「%s」", a.name.c_str(), got.c_str());
        got = join(playKeys(def, hi, "LLR", 3, 150));                       // 很快地連點也要出 C3
        CHECK(got == "n1 n2 c3", "%s 快速連點 LLR：實際「%s」", a.name.c_str(), got.c_str());
    }
    // 一個擺好的場面：玩家在原點面向 -Z，敵兵站在指定位置不動（把 AI 的視野關掉）
    auto arena = [&](const char* hero, SimDef& d, Sim& sim) {
        d = def.sim; d.spawns.clear();
        for (auto& a : d.arch) if (!a.hero) { a.sight = 0; a.shoutChance = 0; }
        sim.init(&d, nullptr, 9);
        for (size_t i = 0; i < d.arch.size(); i++) if (d.arch[i].name == hero) sim.addPlayer((int)i, 0, 0, 0);
    };
    auto archOf = [&](const char* n) { for (size_t i = 0; i < def.sim.arch.size(); i++) if (def.sim.arch[i].name == n) return (int)i; return 0; };
    auto run = [&](Sim& sim, const std::string& keys, int ticks) { for (int t = 0; t < ticks; t++) { Input in; if (t % 9 == 0 && t / 9 < (int)keys.size()) in.pressed = keys[t / 9] == 'L' ? BTN_LIGHT : BTN_HEAVY; sim.step(&in, 1); } };
    { // 抓摔：舉盾的人也抓得起來，摔下去扣 85
        SimDef d; Sim sim; arena("spear", d, sim);
        int g = sim.spawn(archOf("guard"), 0, -1.6, PI); sim.ents[g].guardUp = true; sim.ents[g].state = S_GUARD;
        f32 hp0 = sim.ents[g].hp; bool held = false;
        for (int t = 0; t < 60; t++) { Input in; if (t == 0) in.pressed = BTN_HEAVY; sim.step(&in, 1); if (sim.ents[g].state == S_HELD) held = true; }
        CHECK(held, "擒摔沒有抓到面前舉盾的人");
        CHECK(mabs(hp0 - sim.ents[g].hp - 85) < 0.5f, "擒摔應該扣 85，實際 %.1f", hp0 - sim.ents[g].hp);
    }
    { // 範圍爆發：C3 三段的震波打得到背後 6 m 的人，而且破防
        SimDef d; Sim sim; arena("spear", d, sim);
        int b = sim.spawn(archOf("raider"), 5, 1, 0), far = sim.spawn(archOf("raider"), 0, 14, 0);
        run(sim, "LLRRR", 200);
        CHECK(sim.ents[b].hp < d.arch[sim.ents[b].arch].hp - 30 || !sim.ents[b].used, "震地破防沒有打到側後方 6 m 的人");
        CHECK(sim.ents[far].used && sim.ents[far].hp == d.arch[sim.ents[far].arch].hp, "震地破防不該打到 15 m 外的人");
    }
    { // 閃到背後
        SimDef d; Sim sim; arena("dagger", d, sim);
        int g = sim.spawn(archOf("guard"), 0, -5, PI);
        Input in; in.pressed = BTN_HEAVY; sim.step(&in, 1);
        bool behind = false;
        for (int t = 0; t < 12; t++) { Input none; sim.step(&none, 1); if (sim.ents[sim.players[0]].z < sim.ents[g].z - 0.3) behind = true; }
        CHECK(behind, "影襲沒有閃到目標背後（玩家 z=%.2f，目標 z=%.2f）", sim.ents[sim.players[0]].z, sim.ents[g].z);
    }
    { // 穿透的飛行物：一排三個人各打一次、只打一次
        SimDef d; Sim sim; arena("spear", d, sim);
        int e[3]; for (int k = 0; k < 3; k++) e[k] = sim.spawn(archOf("guard"), 0, -8 - 3.0 * k, PI);
        run(sim, "LLLLLR", 110);
        for (int k = 0; k < 3; k++) CHECK(mabs(d.arch[sim.ents[e[k]].arch].hp - sim.ents[e[k]].hp - 22) < 0.5f, "後躍突刺波應該讓第 %d 個人剛好扣 22，實際 %.1f", k + 1, d.arch[sim.ents[e[k]].arch].hp - sim.ents[e[k]].hp);
    }
    { // 繞場的飛盾：四周的人都打得到，而且會再打第二次
        SimDef d; Sim sim; arena("knight", d, sim);
        int e[4]; const f64 px[4] = {4.5, -4.5, 0, 0}, pz[4] = {0, 0, 4.5, -4.5};
        for (int k = 0; k < 4; k++) e[k] = sim.spawn(archOf("guard"), px[k], pz[k], 0);
        run(sim, "LLLR", 36 + 38);
        int hit = 0; for (int k = 0; k < 4; k++) if (sim.ents[e[k]].hp < d.arch[sim.ents[e[k]].arch].hp) hit++;
        CHECK(hit == 4, "飛盾繞場應該打到四周 4 個人，實際 %d 個", hit);
        CHECK(sim.shots.empty() || !sim.shots[0].used || sim.shots[0].age > 0.3f, "飛盾應該還在飛");
    }
    { // 留在原地的箭雨＋結束時的爆炸
        SimDef d; Sim sim; arena("bow", d, sim);
        int e = sim.spawn(archOf("guard"), 5, -3, 0);
        run(sim, "LLLR", 36 + 75);
        f32 lost = d.arch[sim.ents[e].arch].hp - sim.ents[e].hp;
        CHECK(lost > 11 * 3 + 40 - 1, "箭雨應該打好幾下再炸開，實際只扣 %.0f", lost);
    }
    { // 不會輸：血歸零倒地後自己起身，血回滿
        SimDef d; Sim sim; arena("iron", d, sim);
        Ent& me = sim.ents[sim.players[0]];
        Ent foe; foe.team = 1; SimHit h; h.damage = 500;
        sim.applyHit(foe, me, h, 0, 1);
        bool down = false;
        for (int t = 0; t < 150; t++) { Input none; sim.step(&none, 1); if (sim.ents[sim.players[0]].state == S_DOWN) down = true; }
        CHECK(down && !sim.lost && sim.ents[sim.players[0]].hp == d.arch[sim.ents[sim.players[0]].arch].hp, "倒地後應該起身、血回滿、不算輸");
    }
    { // 換人
        SimDef d; Sim sim; arena("spear", d, sim);
        sim.setPlayerArch(0, archOf("knight"));
        CHECK(d.arch[sim.ents[sim.players[0]].arch].name == "knight", "換成星盾失敗");
        CHECK(join(playKeys(def, archOf("knight"), "R", 9, 60)) == "c1", "換人後的招式不對");
    }
    // 規則經 JSON 往返後，跑出來的結果要一樣（伺服器與瀏覽器用同一份規則）
    Run a = simulate(def, recipe, 900, false), c = simulate(def, recipe, 900, true);
    CHECK(a.hash == c.hash, "規則經 JSON 往返後結果不同（%08x / %08x）", a.hash, c.hash);
    CHECK(a.kills > 0, "腳本一個敵人都沒打倒");
    printf("  900 步：擊破 %d、場上 %d、玩家血量 %.0f；每步 %.3f ms\n", a.kills, a.alive, a.hp, a.msPerTick);
}

static void testCodecs() {
    printf("[小東西]\n");
    Input in; in.mx = 0.5f; in.mz = -1; in.yaw = 2.5f; in.pitch = -0.4f; in.held = 0x155; in.pressed = 0x42;
    u8 b[INPUT_BYTES]; encodeInput(in, b);
    Input out; CHECK(decodeInput(b, INPUT_BYTES, out), "輸入解不開");
    CHECK(mabs(out.mx - 0.5f) < 0.01f && mabs(out.mz + 1) < 0.01f && mabs(out.yaw - 2.5f) < 1e-3f && mabs(out.pitch + 0.4f) < 1e-3f && out.held == 0x155 && out.pressed == 0x42, "輸入往返後不一樣");
    CHECK(!decodeInput(b, 3, out), "太短的輸入應該失敗");
    std::string err;
    Json j = Json::parse("{\"a\": [1, 2.5, \"x\\n\\u4e2d\"], \"b\": {\"c\": true, \"d\": null}}", &err);
    CHECK(err.empty() && j["a"][1].f() == 2.5f && j["a"][2].str() == "x\n中" && j["b"]["c"].boolean(), "JSON 讀錯");
    Json k = Json::parse(j.dump(), &err);
    CHECK(err.empty() && k.dump() == j.dump(), "JSON 往返後不一樣");
    Json bad = Json::parse("{\"a\": [1, 2", &err);
    CHECK(!err.empty(), "壞掉的 JSON 應該回報錯誤");
    std::vector<u8> raw = {0, 1, 2, 250, 251, 252, 253}; std::vector<u8> back;
    CHECK(unbase64(base64(raw.data(), raw.size()), back) && back == raw, "base64 往返後不一樣");
}

// ---------------------------------------------------------------- 程式化建模：噪聲、基本形狀、修改器、減面、物件配方
static u64 meshHash(const Mesh& m) {
    u64 h = 1469598103934665603ULL;
    auto mix = [&](i64 v) { h = (h ^ (u64)v) * 1099511628211ULL; };
    for (auto& v : m.v) { mix((i64)mfloor(v.p.x * 20000 + 0.5f)); mix((i64)mfloor(v.p.y * 20000 + 0.5f)); mix((i64)mfloor(v.p.z * 20000 + 0.5f)); mix(v.c.r | (v.c.g << 8) | (v.c.b << 16)); mix(v.ao); }
    for (u32 i : m.idx) mix(i);
    return h;
}
static bool meshSane(const Mesh& m, std::string& why) {
    if (m.idx.size() % 3) { why = "索引數不是 3 的倍數"; return false; }
    for (u32 i : m.idx) if (i >= m.v.size()) { why = "索引超出頂點數"; return false; }
    for (auto& v : m.v) {
        if (!(mabs(v.p.x) < 1e4f && mabs(v.p.y) < 1e4f && mabs(v.p.z) < 1e4f)) { why = "頂點位置不是有限的數"; return false; }
        f32 l = len(v.n);
        if (!(l > 0.9f && l < 1.1f)) { why = "法線長度不是 1（" + std::to_string(l) + "）"; return false; }
    }
    return true;
}
static void testModeling() {
    printf("[程式化建模]\n");
    // 噪聲：同樣的輸入永遠一樣、範圍合理、不同種子不同
    {
        f32 lo = 1e9f, hi = -1e9f, sum = 0; int same = 0, diff = 0;
        Rng r(7, 1);
        for (int i = 0; i < 4000; i++) {
            Vec3 p(r.range(-40, 40), r.range(-40, 40), r.range(-40, 40));
            f32 a = noise3(p, 3), b = noise3(p, 3), c = noise3(p, 4);
            same += a == b; diff += a != c;
            lo = mmin(lo, a); hi = mmax(hi, a); sum += fbm3(p, 4, 3);
            Cell w = worley3(p, 3);
            if (w.f1 > w.f2 || w.f1 < 0) same = -100000;
            f32 rg = ridged3(p, 3, 3);
            if (rg < -0.01f || rg > 1.01f) same = -100000;
        }
        CHECK(same == 4000, "噪聲同樣的輸入結果不同，或 worley／ridged 的範圍不對");
        CHECK(diff > 3900, "換種子後噪聲應該不同（只有 %d／4000 不同）", diff);
        CHECK(lo < -0.5f && hi > 0.5f && lo > -1.3f && hi < 1.3f, "梯度噪聲的範圍不對：%.2f～%.2f", lo, hi);
        CHECK(mabs(sum / 4000) < 0.05f, "fbm 的平均應該接近 0，實際 %.3f", sum / 4000);
        CHECK(mabs(noise3(Vec3(1.5f, 2.25f, -3.75f), 9) - noise3(Vec3(1.5f, 2.25f, -3.75f), 9)) == 0, "噪聲不確定");
    }
    // 基本形狀：面都朝外（體積是正的而且是對的）
    {
        PolyMesh b; u16 m = b.mat(PMat());
        b.box({-1, -1, -1}, {1, 1, 1}, m);
        CHECK(mabs(b.volume() - 8) < 1e-3f, "方塊體積 %.4f", b.volume());
        size_t f0 = b.f.size();
        b.bevel(0.1f);
        CHECK(b.f.size() == 26 && b.v.size() == 24, "倒角後應該是 26 面 24 頂點，實際 %zu 面 %zu 頂點（原本 %zu 面）", b.f.size(), b.v.size(), f0);
        CHECK(b.volume() < 8 && b.volume() > 7.8f, "倒角後體積 %.4f", b.volume());
        PolyMesh l; m = l.mat(PMat());
        l.lathe({{0, 0}, {1, 0}, {1, 2}, {0, 2}}, 48, m);
        CHECK(mabs(l.volume() - PI * 2) < 0.05f, "圓柱體積 %.4f（應約 %.4f）", l.volume(), PI * 2);
        PolyMesh e; m = e.mat(PMat());
        e.extrude({{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2}}, 0, 1, m);      // L 形（凹多邊形）
        CHECK(mabs(e.volume() - 3) < 1e-3f, "L 形擠出的體積 %.4f", e.volume());
        PolyMesh e2; m = e2.mat(PMat());
        e2.extrude({{0, 2}, {1, 2}, {1, 1}, {2, 1}, {2, 0}, {0, 0}}, 0, 1, m);     // 同一個形狀、順時針給
        CHECK(mabs(e2.volume() - 3) < 1e-3f, "順時針的輪廓應該自動轉向，體積 %.4f", e2.volume());
        PolyMesh sp; m = sp.mat(PMat());
        sp.sphere({0, 0, 0}, Vec3(1), 12, m);
        CHECK(mabs(sp.volume() - 4.18879f) < 0.12f, "球的體積 %.4f", sp.volume());
        PolyMesh sw; m = sw.mat(PMat());
        sw.sweep({{0, 0, 0}, {0, 1, 0}, {0, 2, 0}}, [](f32) { return 0.5f; }, 32, m);
        CHECK(mabs(sw.volume() - PI * 0.5f) < 0.03f, "管子的體積 %.4f（應約 %.4f）", sw.volume(), PI * 0.5f);
        Mesh out; b.toMesh(out);
        std::string why;
        CHECK(meshSane(out, why) && out.tris() == 44, "倒角方塊轉成三角形：%s（%zu 個三角形）", why.c_str(), out.tris());
    }
    // 每一種道具都建得出來、結果一樣、遠距離版本比較省
    {
        std::string types = propTypes(), bad;
        size_t n = 0, lodWorse = 0;
        for (size_t i = 0; i <= types.size(); ) {
            size_t e = types.find(',', i);
            if (e == std::string::npos) e = types.size();
            std::string t = types.substr(i, e - i);
            while (!t.empty() && t[0] == ' ') t.erase(0, 1);
            i = e + 1;
            if (t.empty() || t == "model") continue;
            Json spec = Json::obj(); spec.set("type", t);
            Mesh a, b, lod, far; PropInfo ia; std::string err, why;
            bool ok = buildProp(spec, a, &ia, &err) && buildProp(spec, b) && a.tris() > 0 && meshSane(a, why) && meshHash(a) == meshHash(b) && ia.box.valid();
            if (!ok) bad += t + "（" + (err.empty() ? why.empty() ? "兩次結果不同或沒有三角形" : why : err) + "） ";
            propLod(spec, a, lod, &far);
            if (lod.tris() > a.tris() || far.tris() > lod.tris() || !meshSane(far, why)) lodWorse++;
            n++;
        }
        CHECK(bad.empty(), "有道具建不出來或不確定：%s", bad.c_str());
        CHECK(n >= 30 && lodWorse == 0, "道具 %zu 種，其中 %zu 種的遠距離版本反而比較多面或壞掉", n, lodWorse);
        Json tree = Json::obj(); tree.set("type", "tree");
        Mesh m, lod, far; buildProp(tree, m); propLod(tree, m, lod, &far);
        CHECK(m.tris() > 3000 && lod.tris() < m.tris() / 3 && far.tris() < lod.tris() / 2, "樹的三級面數：%zu／%zu／%zu", m.tris(), lod.tris(), far.tris());
        Json t2 = tree; t2.set("seed", 9);
        Mesh m2; buildProp(t2, m2);
        CHECK(meshHash(m) != meshHash(m2), "換種子後樹應該長得不一樣");
    }
    // 減面：面數降下來、外框幾乎不變、法線還是對的
    {
        Json rock = Json::obj(); rock.set("type", "rock"); rock.set("ao", Json(false));
        Mesh m; buildProp(rock, m);
        Aabb b0 = m.bounds(); size_t t0 = m.tris();
        Mesh d = m;
        size_t got = decimate(d, t0 / 5);
        Aabb b1 = d.bounds();
        std::string why;
        CHECK(got == d.tris() && got <= t0 / 5 + 4 && got >= t0 / 12, "減面：%zu → %zu（目標 %zu）", t0, got, t0 / 5);
        CHECK(meshSane(d, why), "減面後的網格：%s", why.c_str());
        Vec3 e0 = b0.hi - b0.lo, e1 = b1.hi - b1.lo;
        CHECK(mabs(e0.x - e1.x) < e0.x * 0.12f && mabs(e0.y - e1.y) < e0.y * 0.15f && mabs(e0.z - e1.z) < e0.z * 0.12f, "減面後外框變太多：%.2f×%.2f×%.2f → %.2f×%.2f×%.2f", e0.x, e0.y, e0.z, e1.x, e1.y, e1.z);
        int off = 0;      // 每個角的法線都要和它所在的面差不多同方向
        for (size_t t = 0; t + 2 < d.idx.size(); t += 3) {
            Vec3 fn = cross(d.v[d.idx[t + 1]].p - d.v[d.idx[t]].p, d.v[d.idx[t + 2]].p - d.v[d.idx[t]].p);
            if (len(fn) < 1e-9f) continue;
            fn = norm(fn);
            for (int k = 0; k < 3; k++) if (dot(d.v[d.idx[t + k]].n, fn) < 0.3f) off++;
        }
        CHECK(off == 0, "減面後有 %d 個角的法線和面對不上", off);
    }
    // 物件配方：零件、修改器、擺放的座標、錯誤訊息、拼錯的欄位
    {
        auto build = [](const char* text, Mesh& m, std::string& err) {
            std::string e; Json j = Json::parse(text, &e);
            if (!e.empty()) { err = "JSON：" + e; return false; }
            err.clear();
            return buildProp(j, m, nullptr, &err);
        };
        Mesh m; std::string err;
        CHECK(build(R"({"type":"model","ao":false,"parts":[{"shape":"box","size":[0.2,1,0.2],"at":[1,0,0.5],"mods":[{"mirror":"x"},{"mirror":"z"}]}]})", m, err), "%s", err.c_str());
        Aabb b = m.bounds();
        CHECK(m.tris() == 48 && mabs(b.lo.x + 1.1f) < 1e-4f && mabs(b.hi.x - 1.1f) < 1e-4f && mabs(b.lo.z + 0.6f) < 1e-4f && mabs(b.hi.z - 0.6f) < 1e-4f,
              "mirror 應該在整個物件的座標裡做（四根柱子）：%zu 個三角形，x %.2f～%.2f，z %.2f～%.2f", m.tris(), b.lo.x, b.hi.x, b.lo.z, b.hi.z);
        m = Mesh();
        CHECK(build(R"({"type":"model","ao":false,"parts":[{"shape":"box","size":[0.2,0.2,0.2],"at":[0,0,2],"mods":[{"array":8,"around":"y"}]}]})", m, err), "%s", err.c_str());
        b = m.bounds();
        CHECK(m.tris() == 96 && mabs(b.lo.x + 2.1f) < 0.02f && mabs(b.hi.x - 2.1f) < 0.02f && mabs(b.lo.z + 2.1f) < 0.02f, "環狀陣列應該繞著物件的原點：x %.2f～%.2f，z %.2f～%.2f", b.lo.x, b.hi.x, b.lo.z, b.hi.z);
        m = Mesh();
        CHECK(build(R"({"type":"model","ao":false,"parts":[{"at":[3,0,0],"mods":[{"mirror":"x"},{"array":2,"offset":[0,2,0]}],"parts":[{"shape":"box","size":[1,1,1]},{"prop":"crate","at":[0,1,0]}]}]})", m, err), "%s", err.c_str());
        b = m.bounds();
        CHECK(mabs(b.lo.x + 3.5f) < 0.02f && mabs(b.hi.x - 3.5f) < 0.02f && b.hi.y > 3.9f, "整組零件的 mirror／array：x %.2f～%.2f，高 %.2f", b.lo.x, b.hi.x, b.hi.y);
        m = Mesh();
        CHECK(build(R"({"type":"model","ao":false,"parts":[{"shape":"box","size":[2,0.1,2],"mods":[{"scatter":{"shape":"sphere","radius":0.05,"segments":1},"spacing":0.3,"up":0.9,"seed":2}]}]})", m, err), "%s", err.c_str());
        CHECK(m.tris() > 12 + 12 * 20 && m.bounds().hi.y > 0.15f && m.bounds().lo.y > -1e-3f, "scatter 應該只撒在朝上的面：%zu 個三角形，y %.2f～%.2f", m.tris(), m.bounds().lo.y, m.bounds().hi.y);
        m = Mesh();
        CHECK(build(R"({"type":"model","ao":false,"parts":[{"shape":"cylinder","radius":0.3,"height":2,"sides":8,"segments":6,"mods":[{"taper":0.5},{"twist":90},{"bend":40},{"subdivide":1},{"noise":0.02},{"weather":0.5}]},
                     {"shape":"blob","items":[{"ball":[0,0.3,0,0.3]},{"cut":{"ball":[0.2,0.5,0,0.2]}}]},{"shape":"lathe","profile":[[0,0],[0.3,0.1],[0.4,0.4]],"mods":[{"solidify":0.02}]},
                     {"shape":"tube","path":[[0,0,0],[1,1,0],[2,1,1]],"radius":[0.1,0.05],"smooth":4},{"shape":"extrude","outline":[[0,0],[1,0],[0.5,1]],"depth":0.2,"mods":[{"bevel":0.02},{"crease":30},{"smooth":2}]},
                     {"shape":"plane","size":[1,1],"segments":[4,4],"at":[0,2,0]},{"shape":"cone","radius":0.2,"height":0.5,"glow":8}]})", m, err), "%s", err.c_str());
        std::string why;
        CHECK(meshSane(m, why) && m.tris() > 800, "各種形狀與修改器：%s（%zu 個三角形）", why.c_str(), m.tris());
        m = Mesh();
        CHECK(!build(R"({"type":"model","parts":[{"shape":"cube"}]})", m, err) && err.find("parts[0]") != std::string::npos && err.find("box") != std::string::npos, "不認得的形狀要說是哪個零件、有哪些可用：%s", err.c_str());
        CHECK(!build(R"({"type":"model","parts":[{"shape":"box","mods":[{"bevle":0.1}]}]})", m, err) && err.find("bevel") != std::string::npos, "不認得的修改器要列出可用的：%s", err.c_str());
        CHECK(!build(R"({"type":"model","parts":[{"parts":[{"shape":"box"}],"mods":[{"bevel":0.1}]}]})", m, err) && err.find("array") != std::string::npos, "整組零件只能用 array／mirror：%s", err.c_str());
        CHECK(!build(R"({"type":"model"})", m, err) && !err.empty(), "沒有 parts 要回報錯誤");
        CHECK(!build(R"({"type":"dragon"})", m, err) && err.find("rock") != std::string::npos, "不認得的道具種類要列出可用的：%s", err.c_str());
        std::vector<std::string> warn;
        Json typo = Json::parse(R"({"type":"model","parts":[{"shape":"box","sizee":[1,1,1],"note":"給人看的","mods":[{"bevel":0.02,"angel":20},{"array":3,"offset":[1,0,0]}]}]})");
        CHECK(lintProp(typo, warn) && warn.size() == 2 && warn[0].find("parts[0].sizee") == 0 && warn[1].find("parts[0].mods[0].angel") == 0, "拼錯的欄位應該剛好抓到兩個，實際 %zu 個%s%s", warn.size(), warn.empty() ? "" : "：", warn.empty() ? "" : warn[0].c_str());
        warn.clear();
        Json fine = Json::parse(R"({"type":"tree","style":"birch","height":7,"seed":4})");
        CHECK(lintProp(fine, warn) && warn.empty(), "正確的規格不該有提醒：%s", warn.empty() ? "" : warn[0].c_str());
    }
}

// 世界：撒的東西不會擠在一起、密度不變、同一條規則有好幾種長相；具名的物件
static void testArenaWet() {
    printf("[戰場圍欄與濕地面]\n");
    std::string err;
    Json j = Json::parse(R"({"seed": 5, "extent": 512, "chunk": 64, "levels": 3, "terrain": {"amplitude": 0},
        "models": {"gate": {"parts": [{"shape": "box", "size": [8, 5, 0.4]}]}},
        "zones": [{"name": "a", "groundKind": "stone", "wet": 0.6}],
        "structures": [{"type": "arena", "at": [0, 0], "half": 30, "gate": 10, "gateProp": "gate"},
                       {"type": "rooms", "at": [150, 150], "wet": 1, "grid": ["####", "#..#", "####"]}]})", &err);
    WorldRecipe r;
    CHECK(err.empty() && r.load(j, &err), "%s", err.c_str());
    int walls = 0, gates = 0, lights = 0, towers = 0, inGate = 0, outside = 0;
    for (auto& p : r.placed) {
        std::string t = r.props[p.prop].str("type", "");
        f64 ax = mabs((f32)p.x), az = mabs((f32)p.z);
        if (t == "wall") {
            walls++;
            if (mmin(ax, az) < 4.9 && mmax(ax, az) > 29) inGate++;          // 門口那 10 公尺不能有牆
            if (mabs((f32)mmax(ax, az) - 30) > 0.01f) outside++;             // 牆都在邊上
            if (mmin(ax, az) > 28.01f) outside++;                           // 不超出角落
        } else if (t == "model") gates++;
        else if (t == "tower") towers++;
        if (p.lightRange > 0) lights++;
    }
    CHECK(walls == 4 * 2 * 7 && gates == 4 && towers == 4 && lights == 8, "戰場：牆 %d 段（要 56）、門 %d、塔 %d、燈 %d", walls, gates, towers, lights);
    CHECK(inGate == 0 && outside == 0, "戰場的牆位置不對：擋住門口 %d 段、沒貼在邊上 %d 段", inGate, outside);
    // 濕地面：材質種類的高 3 位元是濕的程度；房間裡用房間自己的
    NodeData d; r.generate(0, 0, 0, d);
    u8 k0 = d.col[3];
    CHECK((k0 & 31) == K_STONE && (k0 >> 5) == 4, "分區的 wet 0.6 應該存成 4／7，種類還是 stone，實際 種類 %d 濕 %d", k0 & 31, k0 >> 5);
    NodeData d2; r.generate(0, 2, 2, d2);
    int wetRoom = 0;
    for (size_t i = 0; i < d2.col.size() / 4; i++) if ((d2.col[i * 4 + 3] & 31) == K_TILE && (d2.col[i * 4 + 3] >> 5) == 7) wetRoom++;
    CHECK(wetRoom > 0, "房間的 wet 1 沒有寫進地板");
    Json bad = Json::parse(R"({"zones": [{"name": "a", "groundKind": "lava"}]})", &err);
    WorldRecipe rb; std::string e2;
    CHECK(!rb.load(bad, &e2) && e2.find("lava") != std::string::npos, "不認得的 groundKind 應該報錯：%s", e2.c_str());
}

static void testGroundCover() {
    printf("[整平的地方的草、不擋路的道具、遠山]\n");
    std::string err;
    Json j = Json::parse(R"({"seed": 7, "extent": 512, "chunk": 64, "levels": 3, "terrain": {"amplitude": 0},
        "zones": [{"name": "a", "env": {"mountains": 1.2, "mountainColor": "#8080a0"},
                   "scatter": [{"prop": {"type": "grass"}, "density": 0.3, "onFlat": true},
                               {"prop": {"type": "bush"}, "density": 0.3},
                               {"prop": {"type": "rock", "size": 0.2, "solid": false}, "density": 0.05, "onFlat": true, "variants": 1}]}],
        "flatten": [{"at": [0, 0], "radius": 40}],
        "structures": [{"type": "rooms", "at": [20, 20], "grid": ["####", "#..#", "####"], "cell": 3}]})", &err);
    WorldRecipe r;
    CHECK(err.empty() && r.load(j, &err), "%s", err.c_str());
    NodeData d; r.generate(0, 0, 0, d);
    int grassFlat = 0, bushFlat = 0, bushOut = 0, grassRoom = 0, pebble = 0;
    for (auto& in : d.inst) {
        std::string t = r.props[in.prop].str("type", "");
        f32 dist = msqrt(in.x * in.x + in.z * in.z);
        bool room = in.x > 13 && in.x < 27 && in.z > 14.5f && in.z < 25.5f;
        if (t == "grass") { if (room) grassRoom++; else if (dist < 38) grassFlat++; }
        if (t == "bush") { if (dist < 40) bushFlat++; else if (dist > 46) bushOut++; }
        if (t == "rock" && dist < 38 && !room) pebble++;
    }
    CHECK(grassFlat > 100 && pebble > 10, "onFlat 的草與碎石應該長在整平的地方：草 %d、碎石 %d", grassFlat, pebble);
    CHECK(bushFlat == 0 && bushOut > 20, "沒寫 onFlat 的灌木不該長在整平的地方（%d），外面要有（%d）", bushFlat, bushOut);
    CHECK(grassRoom == 0, "室內不該長草（%d）", grassRoom);
    Mesh m; PropInfo a, b; std::string e2;
    Json soft = Json::parse(R"({"type": "rock", "size": 0.2, "solid": false})", &e2), hard = Json::parse(R"({"type": "rock", "size": 0.2})", &e2);
    CHECK(buildProp(soft, m, &a, &e2) && buildProp(hard, m, &b, &e2) && !a.solid && b.solid, "\"solid\": false 的石頭不該擋路（%d／%d）", (int)a.solid, (int)b.solid);
    CHECK(mabs(r.zones[0].env.mountains - 1.2f) < 1e-5f && r.zones[0].env.mountainColor.z > r.zones[0].env.mountainColor.x, "env 的 mountains／mountainColor 沒有讀進來");
}

static void testScatter() {
    printf("[世界的散佈與具名物件]\n");
    std::string err;
    Json j = Json::parse(R"({"seed": 5, "extent": 512, "chunk": 64, "levels": 3, "terrain": {"amplitude": 0},
        "models": {"hut": {"parts": [{"shape": "box", "size": [2, 2, 2]}]},
                   "yard": {"parts": [{"prop": "hut", "at": [3, 0, 0]}, {"prop": {"type": "hut", "color": "#ff0000"}, "at": [-3, 0, 0]}, {"shape": "box"}]},
                   "oak": {"type": "tree", "height": 8}},
        "zones": [{"name": "a", "scatter": [{"prop": {"type": "rock"}, "density": 0.01, "slopeMax": 10}, {"prop": "oak", "density": 0.004, "slopeMax": 10}]}],
        "structures": [{"type": "prop", "prop": "yard", "at": [400, 400]}]})", &err);
    WorldRecipe r;
    CHECK(err.empty() && r.load(j, &err), "%s", err.c_str());
    // 石頭：三種長相（種子不同），編號連在一起
    const ScatterRule& rock = r.zones[0].scatter[0];
    const ScatterRule& oak = r.zones[0].scatter[1];
    CHECK(rock.variants == 3 && r.props[rock.prop].i("seed", 1) != r.props[rock.prop + 1].i("seed", 1), "石頭預設應該有三種長相，實際 %d", (int)rock.variants);
    CHECK(oak.variants == 3 && r.props[oak.prop].str("type", "") == "tree" && r.props[oak.prop].f("height", 0) == 8, "具名的別名（oak → tree）沒有換成內建種類");
    int yard = -1;
    for (size_t i = 0; i < r.props.size(); i++) if (r.props[i].str("type", "") == "model" && r.props[i]["parts"].size() == 3) yard = (int)i;
    CHECK(yard >= 0 && r.props[yard]["parts"][0]["prop"]["type"].str() == "model" && r.props[yard]["parts"][1]["prop"].str("color", "") == "#ff0000", "物件裡用名字引用的零件沒有換成它的配方");
    if (yard >= 0) { Mesh m; std::string e; CHECK(buildProp(r.props[yard], m, nullptr, &e) && m.bounds().hi.x > 3.9f && m.bounds().lo.x < -3.9f, "具名物件建不出來：%s", e.c_str()); }
    // 256 m × 256 m：數量接近密度 × 面積，同一條規則的兩個之間至少隔 0.57 個平均間距
    std::vector<std::pair<f64, f64>> pts[2];
    int kinds[3] = {0, 0, 0};
    for (i32 nz = -2; nz < 2; nz++) for (i32 nx = -2; nx < 2; nx++) {
        NodeData d; r.generate(0, nx, nz, d);
        for (auto& in : d.inst) {
            int rule = in.prop >= rock.prop && in.prop < rock.prop + rock.variants ? 0 : in.prop >= oak.prop && in.prop < oak.prop + oak.variants ? 1 : -1;
            if (rule < 0) continue;
            pts[rule].push_back({nx * 64.0 + in.x, nz * 64.0 + in.z});
            if (rule == 0) kinds[in.prop - rock.prop]++;
        }
    }
    const f32 dens[2] = {0.01f, 0.004f};
    for (int k = 0; k < 2; k++) {
        f64 want = dens[k] * 256 * 256, dmin = 1e9;
        for (size_t a = 0; a < pts[k].size(); a++) for (size_t b = a + 1; b < pts[k].size(); b++) {
            f64 dx = pts[k][a].first - pts[k][b].first, dz = pts[k][a].second - pts[k][b].second;
            dmin = mmin(dmin, (f64)msqrt((f32)(dx * dx + dz * dz)));
        }
        CHECK(mabs((f32)(pts[k].size() - want)) < want * 0.15, "規則 %d：應該約 %.0f 個，實際 %zu 個", k, want, pts[k].size());
        CHECK(dmin >= 0.565 / msqrt(dens[k]), "規則 %d：最近的兩個只隔 %.2f m（應該至少 %.2f m）", k, dmin, 0.57 / msqrt(dens[k]));
    }
    CHECK(kinds[0] > 100 && kinds[1] > 100 && kinds[2] > 100, "三種長相應該都用到：%d／%d／%d", kinds[0], kinds[1], kinds[2]);
    // 表頭往返之後道具表一樣（串流模式的前端拿到的是換好的配方）
    WorldRecipe h;
    CHECK(h.loadHeader(r.header(), &err) && h.props.size() == r.props.size() && h.props[yard >= 0 ? yard : 0].dump() == r.props[yard >= 0 ? yard : 0].dump(), "表頭往返後道具表不一樣");
}

// 人形：機關人（三種樣式）、骷髏，以及人類體型加上角、獠牙、尖耳
// 蒙皮之後的頂點位置
static Vec3 skinnedPos(const Vtx& v, const M34* skin) {
    Vec3 p(0);
    for (int k = 0; k < 4; k++) if (v.w[k]) p = p + skin[v.j[k]].pt(v.p) * (v.w[k] / 255.0f);
    return p * (255.0f / (f32)(v.w[0] + v.w[1] + v.w[2] + v.w[3]));
}

// 下襬骨頭與披風：布料被腿推著走，不黏在腿上、也不讓腿穿出來
static void testCloth() {
    printf("[下襬與披風]\n");
    auto build = [](const char* text, Character& c) { std::string e; Json j = Json::parse(text, &e); return e.empty() && buildCharacter(j, c, &e); };
    Character c, plain;
    bool ok = build(R"({"detail": 1, "body": {"height": 1.78}, "outfit": [{"type": "robe", "color": "#ffffff", "length": 0.8}, {"type": "pants", "color": "#202020"}, {"type": "cape", "color": "#ff0000", "lining": "#ff0000", "length": 0.5}]})", c);
    CHECK(ok, "穿長袍和披風的人物建不出來");
    if (!ok) return;
    const Skeleton& sk = c.sk;
    CHECK(sk.skirtRig && sk.auxUsed == 12, "長袍沒有配下襬骨頭（用了 %d 根附屬骨頭）", sk.auxUsed);
    CHECK(sk.capeN >= 2, "披風沒有記下貼著身體的取樣點（%d 個）", sk.capeN);
    CHECK(build(R"({"outfit": [{"type": "shirt"}, {"type": "pants"}]})", plain) && !plain.sk.skirtRig && plain.sk.auxUsed == 0 && plain.sk.capeN == 0, "沒有下襬、披風的人物不該占附屬骨頭");
    const f32 H = sk.height, hipX = sk.rest[B_THIGH_R].x, hipZ = sk.rest[B_THIGH_L].z, kneeY = sk.rest[B_SHIN_L].y;
    auto white = [](const Vtx& v) { return v.c.r > 215 && v.c.g > 215 && v.c.b > 215; };
    auto red = [](const Vtx& v) { return v.c.r > 200 && v.c.g < 70 && v.c.b < 70; };
    // 長袍在膝蓋高度的四個區塊：左前、左後、右前、右後
    auto zone = [&](const Vtx& v, int right, int back) {
        return white(v) && mabs(v.p.y - kneeY) < 0.05f * H && mabs(mabs(v.p.x) - hipX) < 0.05f && (v.p.x > 0) == (right != 0) && (back ? v.p.z > hipZ + 0.06f : v.p.z < hipZ - 0.06f);
    };
    M34 skin[B_COUNT];
    Pose rest;
    poseRest(sk, rest);
    // 綁定姿勢：什麼都不動
    {
        poseSkin(sk, rest, skin);
        f32 worst = 0;
        for (auto& v : c.mesh.v) worst = mmax(worst, len(skinnedPos(v, skin) - v.p));
        CHECK(worst < 2e-3f, "綁定姿勢下有頂點被移動了 %.4f m", worst);
    }
    // 左腿往前抬 60°：左前的布跟著往前、蓋在膝蓋前面；後片和右邊留在原地
    {
        Pose p = rest;
        for (int b = B_THIGH_L; b <= B_TOE_L; b++) p.rot[b] = qx(60 * DEG);
        poseSkin(sk, p, skin);
        Vec3 j[B_COUNT];
        poseJoints(sk, p, j);
        // 布離腿的軸線多遠（往腿的正面量）：整條腿是剛性地轉 60°，布跟得上的話這個距離和綁定姿勢一樣
        const Vec3 front = rot(qx(60 * DEG), Vec3(0, 0, -1));
        int n[4] = {0, 0, 0, 0};
        f32 lag = 0, backMove = 0, rightBackMove = 0, rightFrontBack = 0;
        for (auto& v : c.mesh.v) {
            Vec3 q = skinnedPos(v, skin);
            if (zone(v, 0, 0)) { n[0]++; lag = mmax(lag, dot(v.p - sk.rest[B_THIGH_L], Vec3(0, 0, -1)) - dot(q - j[B_THIGH_L], front)); }
            if (zone(v, 0, 1)) { n[1]++; backMove = mmax(backMove, len(q - v.p)); }
            if (zone(v, 1, 1)) { n[2]++; rightBackMove = mmax(rightBackMove, len(q - v.p)); }
            if (zone(v, 1, 0)) { n[3]++; rightFrontBack = mmax(rightFrontBack, q.z - v.p.z); }
        }
        CHECK(n[0] > 2 && n[1] > 2 && n[2] > 2 && n[3] > 2, "長袍在膝蓋高度找不到足夠的頂點（%d／%d／%d／%d）", n[0], n[1], n[2], n[3]);
        CHECK(j[B_SHIN_L].z < hipZ - 0.3f, "測試的姿勢不對：膝蓋沒有往前（z %.2f）", j[B_SHIN_L].z);
        CHECK(lag < 0.025f, "抬腿 60° 時腿前面的布落後了 %.3f m（腿會穿出來）", lag);
        CHECK(backMove < 0.03f, "抬腿時後片跟著動了 %.3f m（應該垂著）", backMove);
        CHECK(rightBackMove < 0.03f, "抬左腿時右後方的布動了 %.3f m", rightBackMove);
        CHECK(rightFrontBack < 0.01f, "抬左腿時右前方的布往後退了 %.3f m（只能被中間的布往前帶）", rightFrontBack);
    }
    // 左腿往後擺 40°：左後的布被推到後面，前片垂著
    {
        Pose p = rest;
        for (int b = B_THIGH_L; b <= B_TOE_L; b++) p.rot[b] = qx(-40 * DEG);
        poseSkin(sk, p, skin);
        Vec3 j[B_COUNT];
        poseJoints(sk, p, j);
        const Vec3 behind = rot(qx(-40 * DEG), Vec3(0, 0, 1));
        f32 lag = 0, frontMove = 0;
        for (auto& v : c.mesh.v) {
            Vec3 q = skinnedPos(v, skin);
            if (zone(v, 0, 1)) lag = mmax(lag, dot(v.p - sk.rest[B_THIGH_L], Vec3(0, 0, 1)) - dot(q - j[B_THIGH_L], behind));
            if (zone(v, 0, 0)) frontMove = mmax(frontMove, len(q - v.p));
        }
        CHECK(lag < 0.025f, "腿往後擺 40° 時腿後面的布落後了 %.3f m", lag);
        CHECK(frontMove < 0.03f, "腿往後擺時前片跟著動了 %.3f m（應該垂著）", frontMove);
    }
    // 披風：動作要它掀 30° → 下緣往後（z 變大）、往上，不是轉進身體裡
    auto capeLift = [&](const Pose& p0) {
        Pose p = p0;
        poseSkirt(sk, p);
        poseCape(sk, p);
        Quat rel = norm(conj(p.rot[B_CHEST]) * p.rot[B_BACK]);
        return -mwrapPi(2 * matan2(rel.x, rel.w)) / DEG;
    };
    {
        Pose p = rest;
        p.rot[B_BACK] = qx(-30 * DEG);
        poseSkin(sk, p, skin);
        f32 yLow = 1e9f;
        for (auto& v : c.mesh.v) if (red(v)) yLow = mmin(yLow, v.p.y);
        f32 dz = 1e9f, dy = 1e9f;
        int n = 0;
        for (auto& v : c.mesh.v) if (red(v) && v.p.y < yLow + 0.04f) { Vec3 q = skinnedPos(v, skin); dz = mmin(dz, q.z - v.p.z); dy = mmin(dy, q.y - v.p.y); n++; }
        CHECK(n > 3 && dz > 0.25f && dy > 0.02f, "披風掀 30° 時下緣往後 %.3f m、往上 %.3f m（%d 個頂點）", dz, dy, n);
        CHECK(mabs(capeLift(p) - 30) < 1.5f, "站直時披風應該照動作給的掀 30°，實際 %.1f°", capeLift(p));
    }
    // 整個人前傾 30°：披風已經跟著背斜了 30°，動作要的 30° 不再多掀；要 50° 才多掀 20°
    {
        Pose p = rest, q;
        for (int b = 0; b < B_COUNT; b++) p.rot[b] = qx(-30 * DEG);
        q = p;
        p.rot[B_BACK] = norm(p.rot[B_CHEST] * qx(-30 * DEG));
        q.rot[B_BACK] = norm(q.rot[B_CHEST] * qx(-50 * DEG));
        CHECK(mabs(capeLift(p)) < 1.5f, "前傾 30° 時披風多掀了 %.1f°", capeLift(p));
        CHECK(mabs(capeLift(q) - 20) < 1.5f, "前傾 30°、要掀 50° 時實際多掀 %.1f°（應該 20°）", capeLift(q));
    }
    // 骨盆和腿往後擺 25°（上身不動）：披風要被臀部和下襬頂起來，下緣不能在它們前面
    {
        Pose p = rest;
        p.rot[B_HIPS] = qx(-25 * DEG);
        for (int b = B_THIGH_L; b <= B_TOE_R; b++) p.rot[b] = qx(-25 * DEG);
        f32 lift = capeLift(p);
        CHECK(lift > 6 && lift < 60, "骨盆往後時披風掀了 %.1f°", lift);
        poseSkirt(sk, p);
        poseCape(sk, p);
        Vec3 j[B_COUNT];
        poseJoints(sk, p, j);
        bool clear = true;
        f32 gap = 1e9f;
        for (int i = 0; i < sk.capeN; i++) {
            int b = sk.capeBone[i];
            Vec3 body = j[b] + rot(p.rot[b], sk.capePt[i] - sk.rest[b]);                       // 身體上那一點現在在哪
            Vec3 cape = j[B_BACK] + rot(p.rot[B_BACK], sk.capePt[i] - sk.rest[B_BACK]);        // 披風上對應的點現在在哪
            Vec3 axis = norm(cape - j[B_BACK]);
            Vec3 outward = norm(cross(Vec3(1, 0, 0), axis));                                   // 披風面朝外的方向
            if (outward.z < 0) outward = outward * -1.0f;
            f32 g = dot(cape - body, outward);
            gap = mmin(gap, g);
            if (g < -0.01f) clear = false;
        }
        CHECK(clear, "披風穿進身體 %.3f m", -gap);
    }
}

static void testHumanoid() {
    printf("[人形]\n");
    auto build = [](const std::string& text, Character& c, std::string* err = nullptr) {
        std::string e;
        Json j = Json::parse(text, &e);
        if (!e.empty()) { if (err) *err = e; return false; }
        return buildCharacter(j, c, err);
    };
    const char* forms[4] = {R"("automaton")", R"({"type": "automaton", "style": "block"})", R"({"type": "automaton", "style": "doll"})", R"("skeleton")"};
    const char* names[4] = {"板甲機關人", "方塊魔像", "木偶", "骷髏"};
    for (int f = 0; f < 4; f++) {
        size_t last = 0;
        for (int d = 0; d <= 2; d++) {
            std::string spec = std::string(R"({"form": )") + forms[f] + R"(, "detail": )" + std::to_string(d) + R"(, "body": {"height": 1.8}, "weapons": [{"type": "sword"}]})";
            Character a, b;
            std::string err, why;
            double t0 = ms();
            bool ok = build(spec, a, &err);
            double dt = ms() - t0;
            CHECK(ok, "%s detail %d 建不出來：%s", names[f], d, err.c_str());
            if (!ok) continue;
            CHECK(meshSane(a.mesh, why) && meshSane(a.lod, why) && meshSane(a.far, why), "%s detail %d：%s", names[f], d, why.c_str());
            Aabb bb = a.mesh.bounds();
            // 高度和體態一致、腳踩在地上；遠的版本面數比較少
            CHECK(bb.hi.y > 1.8f * 0.97f && bb.hi.y < 1.8f * 1.12f && bb.lo.y > -0.03f && bb.lo.y < 0.03f, "%s detail %d 的高度範圍 %.2f～%.2f（身高 1.8）", names[f], d, bb.lo.y, bb.hi.y);
            CHECK(a.far.tris() < a.mesh.tris() && a.lod.tris() <= a.mesh.tris() && a.far.tris() > 150, "%s detail %d 的三級面數 %zu／%zu／%zu", names[f], d, a.mesh.tris(), a.lod.tris(), a.far.tris());
            CHECK(a.mesh.tris() >= last, "%s：detail %d 的面數（%zu）比前一級（%zu）少", names[f], d, a.mesh.tris(), last);
            CHECK(d > 0 || a.mesh.tris() < 9000, "%s 的群眾版本有 %zu 個三角形（一場上百個會太重）", names[f], a.mesh.tris());
            last = a.mesh.tris();
            // 每個頂點的權重加起來是 255；零件是剛性的（只綁一根骨頭），所以權重不是 255 就是 0（武器、手也一樣）
            bool wOk = true;
            for (auto& v : a.mesh.v) if (v.w[0] + v.w[1] + v.w[2] + v.w[3] < 250 || v.j[0] >= B_COUNT) wOk = false;
            CHECK(wOk, "%s detail %d 有頂點的蒙皮權重不對", names[f], d);
            CHECK(build(spec, b) && meshHash(a.mesh) == meshHash(b.mesh) && meshHash(a.far) == meshHash(b.far), "%s detail %d 兩次生成的結果不一樣", names[f], d);
            CHECK(dt < 3000, "%s detail %d 生成花了 %.0f ms", names[f], d, dt);
            CHECK(a.weapon == "sword", "%s 的武器沒有掛上", names[f]);
        }
    }
    // 體態一樣有效：壯的比瘦的寬，高的比矮的高
    {
        Character thin, wide, tall;
        CHECK(build(R"({"form": "automaton", "body": {"height": 1.8, "build": 0.0}})", thin) && build(R"({"form": "automaton", "body": {"height": 1.8, "build": 1.0, "shoulders": 1.3}})", wide) && build(R"({"form": "skeleton", "body": {"height": 2.6}})", tall), "體態不同的人形建不出來");
        Aabb a = thin.mesh.bounds(), b = wide.mesh.bounds(), c = tall.mesh.bounds();
        CHECK(b.hi.x - b.lo.x > (a.hi.x - a.lo.x) * 1.12f, "壯的機關人（寬 %.2f）沒有比瘦的（寬 %.2f）寬", b.hi.x - b.lo.x, a.hi.x - a.lo.x);
        CHECK(c.hi.y > 2.5f && c.hi.y < 2.9f, "2.6 m 的骷髏實際高 %.2f", c.hi.y);
    }
    // 人形也能穿衣服；不認得的種類要說清楚
    {
        Character bare, dressed, x;
        std::string err;
        CHECK(build(R"({"form": "skeleton", "detail": 1})", bare) && build(R"({"form": "skeleton", "detail": 1, "outfit": [{"type": "helmet"}, {"type": "cape"}]})", dressed) && dressed.mesh.tris() > bare.mesh.tris() + 200, "骷髏穿上頭盔與披風之後面數沒有增加");
        CHECK(!build(R"({"form": "slime"})", x, &err) && err.find("slime") != std::string::npos && err.find("skeleton") != std::string::npos, "不認得的 form 的錯誤訊息：%s", err.c_str());
        err.clear();
        CHECK(!build(R"({"form": {"type": "automaton", "style": "mecha"}})", x, &err) && err.find("mecha") != std::string::npos && err.find("plate") != std::string::npos, "不認得的 style 的錯誤訊息：%s", err.c_str());
    }
    // 人類體型的非人特徵：角讓頭頂變高，尖耳讓頭變寬
    {
        Character plain, horned, eared;
        CHECK(build(R"({"detail": 1, "hair": {"style": "bald"}})", plain) && build(R"({"detail": 1, "hair": {"style": "bald"}, "face": {"horns": 0.8, "tusks": 0.6}})", horned) && build(R"({"detail": 1, "hair": {"style": "bald"}, "face": {"ears": "long"}})", eared), "有角、尖耳的人物建不出來");
        // 頭部的範圍（只看頭的骨頭綁的頂點）
        auto headBox = [](const Character& c) { Aabb b; for (auto& v : c.mesh.v) if (v.j[0] == B_HEAD && v.w[0] > 200) b.add(v.p); return b; };
        Aabb p = headBox(plain), h = headBox(horned), e = headBox(eared);
        CHECK(h.hi.y > p.hi.y + 0.08f, "角沒有長出來（頭頂 %.3f → %.3f）", p.hi.y, h.hi.y);
        CHECK(e.hi.x > p.hi.x + 0.02f, "尖耳沒有長出來（頭的半寬 %.3f → %.3f）", p.hi.x, e.hi.x);
        CHECK(horned.mesh.tris() > plain.mesh.tris() + 60, "角與獠牙沒有增加面數");
    }
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "examples";
    testCodecs();
    testModeling();
    testScatter();
    testArenaWet();
    testGroundCover();
    testCloth();
    testHumanoid();
    testGame(dir + "/action/game.json", "action", 1800);
    testGame(dir + "/shooter/game.json", "shooter", 1800);
    testMusou(dir + "/musou/game.json");
    printf("%s：%d 項通過、%d 項失敗\n", g_fail ? "有失敗" : "全部通過", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
