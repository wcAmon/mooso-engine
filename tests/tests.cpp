// 不需要顯示卡的測試：編解碼往返、模擬的確定性、遊戲包的規則部分。
// 用法：mooso-tests <範例資料夾>（裡面要有 action/game.json 與 shooter/game.json）
#include <stdio.h>
#include <string.h>
#include <chrono>

#include "../engine/app/game.h"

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

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : "examples";
    testCodecs();
    testGame(dir + "/action/game.json", "action", 1800);
    testGame(dir + "/shooter/game.json", "shooter", 1800);
    printf("%s：%d 項通過、%d 項失敗\n", g_fail ? "有失敗" : "全部通過", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
