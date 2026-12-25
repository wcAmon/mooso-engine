// 網頁平台層（WebAssembly）：把引擎包成一組 C 函式，由 platform/web/mooso.js 呼叫。
// 這一層不碰瀏覽器：畫面走 gl.h 宣告的函式（mooso.js 轉給 WebGL2），鍵鼠觸控、音效、網路都在 mooso.js，
// 兩邊只交換數字與位元組。
#include <stdlib.h>
#include <string.h>

#include "../../engine/app/game.h"

using namespace mo;

#define WEXPORT(n) extern "C" __attribute__((export_name(#n)))
extern "C" __attribute__((import_module("mooso"), import_name("request_node"))) void js_request_node(int level, int nx, int nz);

namespace mo {
static GlCaps g_caps;
const GlCaps& glCaps() { return g_caps; }
}  // namespace mo

static Gfx* g_gfx = nullptr;
static Game* g_game = nullptr;
static PadState g_pad;
static std::string g_err, g_info;
static f32 g_hud[24], g_stats[24];
static std::vector<f32> g_sfx;
static u8 g_netIn[INPUT_BYTES];

WEXPORT(mooso_alloc) void* mooso_alloc(u32 n) { return malloc(n ? n : 1); }
WEXPORT(mooso_free) void mooso_free(void* p) { free(p); }

// mooso.js 開好 WebGL2 與擴充之後回報能力
WEXPORT(mooso_caps) void mooso_caps(int floatTargets, int floatLinear, int software, int maxSamples, int maxTex) {
    g_caps.floatTargets = floatTargets; g_caps.floatLinear = floatLinear; g_caps.software = software;
    g_caps.maxSamples = maxSamples; g_caps.maxTex = maxTex;
}
WEXPORT(mooso_init) int mooso_init(int tier) {
    if (!g_gfx) { g_gfx = new Gfx; if (!g_gfx->init(tier)) { g_err = "繪圖初始化失敗"; return 0; } }
    else g_gfx->setQuality(qualityTier(tier));
    if (!g_game) g_game = new Game;
    g_game->quality = tier;
    return 1;
}
// 分段載入：begin 之後一直呼叫 step（每一步之間瀏覽器可以更新進度條），回傳 0…1；1＝好了，<0＝失敗（看 mooso_error）
WEXPORT(mooso_load_begin) int mooso_load_begin(const char* json, int len, int remote) {
    g_err.clear();
    g_game->remote = remote != 0;
    if (!g_game->loadBegin(g_gfx, std::string(json, (size_t)len), &g_err)) return 0;
    if (g_game->world.streaming) g_game->world.request = [](int level, i32 nx, i32 nz) { js_request_node(level, nx, nz); };
    return 1;
}
WEXPORT(mooso_load_step) f32 mooso_load_step() { return g_game->loadStep(&g_err); }
WEXPORT(mooso_error) const char* mooso_error() { return g_err.c_str(); }
// 外殼要知道的事（標題、操作方式、目標）
WEXPORT(mooso_info) const char* mooso_info() {
    const GameDef& d = g_game->def;
    Json j = Json::obj();
    j.set("title", d.title); j.set("mode", d.mode); j.set("camera", d.camMode);
    bool shooter = !d.sim.arch.empty() && d.sim.arch[d.playerArch].shooter;
    j.set("shooter", shooter); j.set("objective", d.sim.objective); j.set("goal", d.sim.goal); j.set("timeLimit", (f64)d.sim.timeLimit);
    j.set("tickRate", d.sim.tickRate); j.set("streaming", g_game->world.streaming); j.set("remote", g_game->remote);
    j.set("playerArch", d.playerArch);
    Json hs = Json::arr();          // 可以選的角色（名字對得上遊戲包的 archetypes）
    for (int h : d.heroes) hs.push(Json(d.sim.arch[h].name));
    j.set("heroes", hs); j.set("hero", g_game->hero()); j.set("jumpSprint", d.jumpSprint); j.set("revive", d.sim.revive);
    g_info = j.dump();
    return g_info.c_str();
}
// 每格：先給輸入，再畫
WEXPORT(mooso_input) void mooso_input(f32 mx, f32 my, f32 lookX, f32 lookY, int held, int pressed) {
    g_pad.moveX = mx; g_pad.moveY = my; g_pad.lookX = lookX; g_pad.lookY = lookY; g_pad.held = (u16)held; g_pad.pressed = (u16)pressed;
}
WEXPORT(mooso_frame) void mooso_frame(f32 dt, int w, int h) {
    Game& g = *g_game;
    g.frame(dt, g_pad, w, h, 0);
    g_pad.pressed = 0; g_pad.lookX = g_pad.lookY = 0;
    const Hud& u = g.hud;
    f32 hud[] = {u.hp, (f32)u.kills, (f32)u.combo, (f32)u.wave, (f32)u.alive, (f32)u.ammo, (f32)u.mag, (f32)u.goal, (f32)u.state, u.time, u.timeLimit,
                 u.loading, u.hitMarker, u.damageFlash, u.reloading, (f32)u.shooter, (f32)u.objective, g.aimBlend};
    memcpy(g_hud, hud, sizeof hud);
    g_sfx.clear(); g_sfx.push_back((f32)g.sfx.size());
    for (auto& s : g.sfx) { g_sfx.push_back((f32)s.type); g_sfx.push_back(s.x); g_sfx.push_back(s.y); g_sfx.push_back(s.z); g_sfx.push_back(s.v); }
    g.sfx.clear();
    const Gfx::Stats& st = g_gfx->stats;
    f32 stats[] = {g.stats.simMs, g.stats.animMs, g.stats.worldMs, (f32)g.stats.ents, (f32)g.stats.drawn, (f32)st.draws, (f32)st.tris, (f32)st.lights, (f32)st.giPending,
                   (f32)g.world.stats.nodes, (f32)g.world.stats.pending, (f32)g.camX, g.camY, (f32)g.camZ, g.camYaw, g.camPitch,
                   (f32)g.flyDist, (f32)g.flyHoles, (f32)g.flyMaxPending};
    memcpy(g_stats, stats, sizeof stats);
}
WEXPORT(mooso_hud) const f32* mooso_hud() { return g_hud; }
WEXPORT(mooso_move) const char* mooso_move() { return g_game ? g_game->hudMove.c_str() : ""; }      // 玩家正在出的招式（名字；沒有是空字串）
WEXPORT(mooso_sfx) const f32* mooso_sfx() { return g_sfx.data(); }       // [幾個, (種類, x, y, z, 強度)…]，位置相對聽者
WEXPORT(mooso_stats) const f32* mooso_stats() { return g_stats; }
// 設定：0 畫質級數、1 自動操作、2 重新開始、3 鏡頭朝向（度）、4–6 飛越測試（速度、方向、離地高度）、7 換角色
WEXPORT(mooso_set) void mooso_set(int key, f32 v) {
    if (!g_game) return;
    switch (key) {
    case 0: if (g_gfx) { g_gfx->setQuality(qualityTier((int)v)); g_game->quality = (int)v; } break;
    case 1: g_game->bot = v > 0.5f; break;
    case 2: if (g_game->ready) g_game->restart(); break;
    case 3: g_game->camYaw = v * DEG; break;
    case 4: g_game->flySpeed = v; break;          // 飛越測試的速度（m/s，0＝關）
    case 5: g_game->flyYaw = v * DEG; break;
    case 6: g_game->flyAbove = v; break;
    case 7: g_game->setHero((int)v); break;       // 換成第幾位可以選的角色（從 0 算）
    }
}
// 串流世界：mooso.js 抓到一塊節點資料後交進來（len<0＝抓不到，稍後會再要一次）
WEXPORT(mooso_deliver) void mooso_deliver(int level, int nx, int nz, const u8* data, int len) {
    g_game->world.deliver(level, nx, nz, len < 0 ? nullptr : data, len < 0 ? 0 : (size_t)len);
}
// 連線：伺服器送來的快照；要送給伺服器的輸入
WEXPORT(mooso_snapshot) int mooso_snapshot(const u8* data, int len) {
    Snapshot s;
    if (!decodeSnapshot(data, (size_t)len, s)) return 0;
    g_game->applySnapshot(s);
    return 1;
}
WEXPORT(mooso_net_input) const u8* mooso_net_input() {
    encodeInput(g_game->lastInput, g_netIn);
    g_game->lastInput.pressed = 0;
    return g_netIn;
}
