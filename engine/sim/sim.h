// 玩法模擬：固定步長、可重現。不碰繪圖，所以同一份程式可以跑在瀏覽器（單機）、原生伺服器、Nomen 的 match.wasm。
// 動作遊戲：輕重攻擊連段、命中判定（由動作的 hit 事件自動產生）、防禦、破防、擊退、浮空、倒地、大量敵兵。
// 射擊遊戲：瞄準、連發、彈匣、換彈、命中掃描或飛行的子彈；敵人近戰或遠距。
// 模擬只輸出「快照」（每個角色在哪、在播哪段動作的第幾秒）與「事件」（打中、擊殺、開火…），畫面照著畫。
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "../core/json.h"
#include "../world/solids.h"

namespace mo {

enum Button : u16 { BTN_LIGHT = 1, BTN_HEAVY = 2, BTN_JUMP = 4, BTN_GUARD = 8, BTN_DODGE = 16, BTN_SPRINT = 32, BTN_FIRE = 64, BTN_AIM = 128, BTN_RELOAD = 256, BTN_SPECIAL = 512, BTN_USE = 1024 };
struct Input {
    f32 mx = 0, mz = 0;        // 想往哪走（世界座標，長度 0–1）
    f32 yaw = 0, pitch = 0;    // 鏡頭／準星朝向（弧度；yaw 0 朝 -Z，正值往右）
    u16 held = 0, pressed = 0;
};

// 每個角色原型要用到的動作（對到該風格動作庫裡的名字）
enum ClipSlot : u8 { CL_IDLE, CL_WALK, CL_RUN, CL_SPRINT, CL_BACK, CL_STRAFE_L, CL_STRAFE_R, CL_JUMP, CL_FALL, CL_LAND, CL_GUARD, CL_GUARD_HIT, CL_GUARD_BREAK,
                       CL_HIT, CL_STAGGER, CL_AIR_HIT, CL_KNOCKDOWN, CL_DOWN, CL_GETUP, CL_DEATH, CL_DODGE, CL_DODGE_BACK, CL_SHOUT,
                       CL_AIM, CL_AIM_WALK, CL_AIM_BACK, CL_AIM_LEFT, CL_AIM_RIGHT, CL_FIRE, CL_RELOAD, CL_COUNT };
extern const char* const CLIP_SLOT_NAME[CL_COUNT];

enum HitFlag : u8 { HF_GUARD_BREAK = 1, HF_LAUNCH = 2, HF_KNOCKDOWN = 4, HF_PULL = 8, HF_HEAVY = 16 };
// burst>0：不看扇形，以身前 fwd 公尺為圓心、半徑 burst 炸開（一次）；path>0：從出招的起點到現在位置這條線左右 path 公尺內都算打到（衝過去沿路斬）
struct SimHit { f32 t0 = 0, t1 = 0, az = 0, arc = 120, reach = 2.2f, damage = 10, knock = 2.5f, launch = 0; u8 flags = 0; int proj = -1; f32 burst = 0, fwd = 0, path = 0; };
// 出招中在 t 秒放出飛行物：count 個平均散在 fan 度的扇形裡（fan≥360 就是一整圈）
struct SimEmit { f32 t = 0; int proj = -1; f32 az = 0, fan = 0, pitch = 0, side = 0, fwd = 0.6f; int count = 1; };
struct SimMove {
    std::string name;
    int clip = -1;                 // 該角色動作庫裡的第幾段
    f32 duration = 0.6f, cancel = 0.4f;
    std::vector<SimHit> hits;
    std::vector<f32> fire;         // 發射的時間點
    int proj = -1;
    std::vector<f32> root;         // 每一步的累計根運動：前、右、上（公尺）、轉向（弧度）
    int next = -1;                 // 同一顆鍵再按一次接哪一招（重攻擊的後續）
    f32 armor = 0;                 // >0：出招中不會被一般攻擊打斷；≥2：連浮空、擊倒也打不斷，而且傷害減半
    std::vector<SimEmit> emits;
    f32 safe0 = 0, safe1 = 0;      // 這段時間打不到（後躍、閃身）
    bool back = false;             // 接這一招時先轉身（衝回來）
    f32 grab0 = -1, grab1 = 0, grabSlam = 0, grabDamage = 0, grabReach = 2.0f, grabNear = 0, grabRadius = 2.2f;   // 抓摔：grab0～grab1 之間抓住身前的人（防不住），grabSlam 摔到地上；grabNear：摔下去時波及周圍的傷害
    f32 warpT = -1, warpReach = 7, warpCone = 1.2f, warpGap = 0.9f, warpFar = 3;      // 閃到目標背後；沒有目標就往前閃 warpFar 公尺
};
// path：0 直線、1 繞著主人轉 turns 圈（最遠 far 公尺）、2 往前飛 far 公尺再回到主人手上；ground：貼著地面走；
// interval>0 且 speed=0：留在原地的區域，每 interval 秒打一次範圍內的人；rehit>0：隔這麼久可以再打同一個人；
// blastR>0：結束（撞到東西、落地、時間到）時炸開
struct SimProj { std::string name; f32 speed = 60, gravity = 0, life = 2, radius = 0.2f, damage = 12, knock = 2, launch = 0, spread = 0; u8 flags = 0; int pierce = 0, count = 1; bool hitscan = false;
                 bool ground = false; u8 path = 0; f32 turns = 1, far = 6, interval = 0, rehit = 0, tall = 0, height = -1, blastR = 0, blastDamage = 0, blastKnock = 0, blastLaunch = 0; u8 blastFlags = 0; };
struct SimWeapon { std::string name; int proj = 0; f32 rate = 8, reload = 1.5f, recoil = 1.2f; int mag = 30; bool automatic = true; };
struct SimArch {
    std::string name, character, style;
    bool hero = false, shooter = false;
    u8 team = 1;
    f32 hp = 100, walk = 1.4f, run = 5.5f, sprint = 8.5f, radius = 0.42f, height = 1.75f, jump = 7.5f, mass = 1;
    int clip[CL_COUNT];
    f32 clipLen[CL_COUNT];
    std::vector<int> light, heavy;     // heavy[k]：打了 k 下輕攻擊之後按重攻擊出的那一招
    int dash = -1, jumpAtk = -1, special = -1;
    std::vector<SimWeapon> weapons;
    // 敵兵的個性
    f32 sight = 34, attackRange = 2.0f, attackEvery = 2.6f, guardChance = 0, fleeBelow = 0, shoutChance = 0.06f, leapChance = 0, keepAway = 0, aimTime = 0.7f, ring = 0;
    f32 guardNear = 0, scare = 0;      // guardNear：玩家進到這麼近就舉盾；scare：身邊發生大爆炸時嚇得逃跑的機率
    f32 regen = 0, regenDelay = 4, aimReach = 4.5f;      // 玩家：幾秒沒挨打後每秒回多少血；沒推方向出招時，會自動轉向這麼遠以內的敵人
    std::vector<int> aiMoves;
    int leapMove = -1;
    int score = 1;
    SimArch() { for (auto& c : clip) c = -1; for (auto& l : clipLen) l = 0.5f; }
};
struct SimSpawn { int arch = 0; f64 x = 0, z = 0; f32 radius = 10, interval = 0, start = 0; int count = 10, maxAlive = 60, wave = 0; };
struct SimDef {
    std::vector<SimArch> arch;
    std::vector<SimMove> moves;
    std::vector<SimProj> proj;
    std::vector<SimSpawn> spawns;
    int tickRate = 30;
    f32 gravity = 24;
    std::string objective = "defeat";   // defeat：打倒 goal 個；survive：撐過 timeLimit 秒；clear：全部打倒
    int goal = 100;
    f32 timeLimit = 0;
    int navSize = 96, navRows = 96;     // 尋路格子的邊長（公尺）；每一步最多重算幾列（伺服器時間有限時調小，分幾步做完）
    int engage = 4;                     // 同時會有幾個敵兵貼上來打同一位玩家，其他人在外圈等
    f64 bounds = 0;                     // >0：角色不能離開以原點為中心、邊長 2*bounds 的範圍
    bool revive = false;                // 玩家血量歸零只會倒地，過一下自己起身、血回滿（不會輸）
    Json toJson() const;
    bool fromJson(const Json& j);
};

enum EntState : u8 { S_IDLE, S_MOVE, S_ATTACK, S_GUARD, S_HIT, S_AIR, S_DOWN, S_GETUP, S_DEAD, S_DODGE, S_JUMP, S_RELOAD, S_SHOUT, S_GUARD_BREAK, S_LAND, S_HELD };
struct Ent {
    u16 id = 0;
    u8 arch = 0, state = S_IDLE, team = 0, ai = 0;
    bool used = false, grounded = true, player = false, guardUp = false, sprinting = false, aiming = false;
    f64 x = 0, z = 0;
    f32 y = 0, vy = 0, yaw = 0, kx = 0, kz = 0;      // kx,kz：被打飛的速度
    f32 hp = 1, stateT = 0, speed = 0, moveDir = 0;   // moveDir：移動方向相對面向（弧度）
    i16 move = -1; f32 moveT = 0; u16 serial = 0; u8 chain = 0; u32 hitDone = 0, fireDone = 0;
    u16 clip = 0; f32 clipT = 0; u8 clipSeq = 0;      // 畫面要播的動作與時間；clipSeq 變了表示從頭播
    u16 buffer = 0; f32 bufferT = 0;                  // 預輸入
    u8 q[8] = {0, 0, 0, 0, 0, 0, 0, 0}, qn = 0; f32 qT[8] = {0, 0, 0, 0, 0, 0, 0, 0}, qTap = 0;      // 照順序記住按過的輕／重攻擊（0 輕、1 重），快速連點「輕 輕 重」才不會只記得最後一下
    u32 emitDone = 0; u16 held = 0xffff, heldBy = 0xffff; f32 hurtT = 0;      // held：抓在手上的人；heldBy：被誰抓著；hurtT：多久沒挨打
    f32 cool = 0, aiT = 0, flash = 0, invuln = 0, pitch = 0, fireT = 0, reloadT = 0, recoil = 0;
    u16 target = 0xffff; i16 ammo = 0; u8 weapon = 0;
    u16 lastSerialFrom[4] = {0, 0, 0, 0}; u16 lastSerial[4] = {0, 0, 0, 0}; u8 lastHit[4] = {0, 0, 0, 0}; u8 lastAt = 0;
    f32 ox = 0, oz = 0;                               // 出招開始時的位置與朝向（根運動用）
    f64 ax = 0, az = 0; f32 ayaw = 0;
    int slot = -1;
};
struct Shot { bool used = false; u8 type = 0, team = 0; u16 owner = 0; f64 x = 0, z = 0; f32 y = 0, vx = 0, vy = 0, vz = 0, life = 0; i8 pierce = 0; u16 id = 0;
              f32 age = 0, tickT = 0, rehitT = 0, dx = 0, dz = 1; f64 sx = 0, sz = 0; u16 hit[24]; u8 nHit = 0; };

enum EvType : u8 { EV_HIT = 1, EV_GUARD, EV_KO, EV_SWING, EV_FIRE, EV_IMPACT, EV_STEP, EV_SPAWN, EV_SHOUT, EV_LAND, EV_JUMP, EV_RELOAD, EV_WAVE, EV_WIN, EV_LOSE, EV_BREAK, EV_DRYFIRE, EV_BURST, EV_WARP, EV_GRAB, EV_REVIVE };
struct SimEvent { u8 type = 0; u16 a = 0, b = 0; f32 x = 0, y = 0, z = 0, v = 0, x2 = 0, y2 = 0, z2 = 0; };   // 位置相對 Sim::originX/Z

// 尋路：以玩家為中心的一塊格子（1 m 一格），每格記著「走到玩家還要幾步」。敵兵被牆擋住時照這個走，會自己繞過牆、穿過門。
struct NavField { bool valid = false, open = true, nopen = true; f64 ox = 0, oz = 0, nox = 0, noz = 0; int n = 96, pcx = -1, pcz = -1, buildRow = -1; f32 age = 0; std::vector<u8> blocked, next; std::vector<u16> dist; };

struct Sim {
    const SimDef* def = nullptr;
    const Solids* solids = nullptr;
    std::function<f32(f64, f64)> ground;         // 這一塊還沒載入時問這個（可為空）
    std::vector<Ent> ents;
    std::vector<Shot> shots;
    std::vector<SimEvent> events;                // 這一步發生的事
    std::vector<int> players;                    // 玩家的角色編號
    std::vector<f32> spawnT; std::vector<int> spawned, engaged;
    Rng rng;
    u32 tick = 0;
    f32 time = 0, dt = 1 / 30.0f;
    int kills = 0, combo = 0, wave = 0, alive = 0;
    f32 comboT = 0;
    bool won = false, lost = false;
    u16 nextId = 1, nextShot = 1;

    std::vector<NavField> nav;                   // 每位玩家一塊
    void updateNav(int player);
    bool navClear(const NavField& f, f64 x0, f64 z0, f64 x1, f64 z1) const;      // 兩點之間有沒有牆
    bool navStep(int player, f64 x, f64 z, f32& yaw) const;                      // 從 (x,z) 走向玩家該往哪；false＝直接走過去就好
    bool navToward(int player, f64 tx, f64 tz, f32& yaw) const;                  // 玩家要走到 (tx,tz) 該往哪（自動操作用）
    void init(const SimDef* d, const Solids* s, u32 seed);
    int addPlayer(int arch, f64 x, f64 z, f32 yaw);    // 回傳第幾位玩家（step 的輸入就照這個順序）；角色在 ents[players[k]]
    void removePlayer(int k);                          // 玩家離開：位子空出來給下一個人
    void setPlayerArch(int k, int arch);               // 換一個原型（選角）：位置不變，血回滿
    int spawn(int arch, f64 x, f64 z, f32 yaw);
    void step(const Input* in, int n);
    f32 groundAt(f64 x, f64 z) const;
    Ent* byId(u16 id);

    // ---- 內部 ----
    std::vector<i32> cellHead, cellNext;
    void rebuildGrid();
    template <class F> void nearby(f64 x, f64 z, f32 r, F fn);
    void setState(Ent& e, u8 s);
    void setClip(Ent& e, int slot, bool restart = true);
    void startMove(Ent& e, int mv);
    void stepHero(Ent& e, const Input& in);
    void stepFoe(Ent& e);
    void stepMove(Ent& e);
    void physics(Ent& e, f32 wantX, f32 wantZ);
    void applyHit(Ent& a, Ent& t, const SimHit& h, f32 dirX, f32 dirZ);
    void fireShot(Ent& e, int proj, Vec3 from, Vec3 dir);
    void blast(u16 owner, u8 team, f64 x, f32 y, f64 z, f32 r, const SimHit& h, f32 scareP);
    void endShot(Shot& s, bool hitSomething);
    void stepShots();
    void stepSpawns();
    void ev(u8 type, u16 a, u16 b, f64 x, f32 y, f64 z, f32 v = 0);
    f64 originX = 0, originZ = 0;                // 事件座標的基準（由外面設成繪圖原點）
};

// 快照：畫面只需要這些。可以直接從 Sim 取，也可以編成位元組經網路傳。
struct EntSnap { u16 id = 0; u8 arch = 0, state = 0, flags = 0, clipSeq = 0; u16 clip = 0; f32 clipT = 0; f64 x = 0, z = 0; f32 y = 0, yaw = 0, hp = 0, pitch = 0, flash = 0, moveDir = 0, speed = 0; };
struct ShotSnap { u16 id = 0; u8 type = 0; f64 x = 0, z = 0; f32 y = 0, vx = 0, vy = 0, vz = 0; };
struct Snapshot {
    u32 tick = 0; f32 time = 0;
    std::vector<EntSnap> ents;
    std::vector<ShotSnap> shots;
    std::vector<SimEvent> events;
    int kills = 0, combo = 0, wave = 0, alive = 0, ammo = 0, mag = 0; bool won = false, lost = false, reloading = false;
    u16 playerId = 0;
    f64 evX = 0, evZ = 0;             // 事件座標的基準點
};
void takeSnapshot(const Sim& s, int player, Snapshot& out, f64 cx = 0, f64 cz = 0, f32 radius = 0);
void encodeSnapshot(const Snapshot& s, std::vector<u8>& out);
bool decodeSnapshot(const u8* data, size_t len, Snapshot& out);
// 玩家輸入經網路傳：10 個位元組
const int INPUT_BYTES = 10;
void encodeInput(const Input& in, u8* out);
bool decodeInput(const u8* data, size_t len, Input& out);

}  // namespace mo
