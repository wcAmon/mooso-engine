// 遊戲執行期：讀一份「遊戲包」（JSON：世界配方、人物、動作、角色原型、出生點、目標），
// 把人物／動作／世界全部長出來，然後每格：收輸入 → 跑模擬 → 照快照畫出來。
// 單機時模擬在本機跑；連線時模擬在伺服器跑，這裡只收快照（applySnapshot）。兩種情況畫面走同一條路。
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "../anim/animator.h"
#include "../gen/body.h"
#include "../gfx/render.h"
#include "../sim/sim.h"
#include "../world/world.h"

namespace mo {

struct PadState {                 // 平台層每格填這個（鍵鼠、觸控、手把都轉成同一種）
    f32 moveX = 0, moveY = 0;     // 右、前（-1…1）
    f32 lookX = 0, lookY = 0;     // 這一格鏡頭要轉多少（弧度）
    u16 held = 0, pressed = 0;
};
struct Hud {                      // 平台層拿去畫介面
    f32 hp = 1; i32 kills = 0, combo = 0, wave = 0, alive = 0, ammo = 0, mag = 0, goal = 0;
    i32 state = 0;                // 0 進行中、1 贏、2 輸、3 載入中
    f32 time = 0, timeLimit = 0, loading = 0, hitMarker = 0, damageFlash = 0, reloading = 0;
    i32 shooter = 0, objective = 0;   // objective：0 defeat、1 survive、2 clear
};
struct Sfx { u8 type; f32 x, y, z, v; };   // 給平台層放音效：位置相對聽者

struct GameDef {
    Json pack;
    std::string title, mode;
    SimDef sim;
    struct Arch { int character = -1, motion = -1; f32 weaponReach = 0; Vec3 trail{1, 1, 1}; bool trailOn = true; std::string label, role, tip; };
    struct ProjLook { int look = 0; f32 size = 1, tilt = 0; Vec3 color{9, 8, 6}; };      // 飛行物的外觀（規則不看這個）
    std::vector<ProjLook> proj;
    std::vector<int> heroes;          // 可以選的原型
    bool jumpSprint = false;          // 操作：移動中按住跳躍鍵＝衝刺，點一下才是跳
    std::vector<Arch> arch;
    std::vector<Character> characters;
    std::vector<std::string> characterNames;
    std::vector<MotionSet> motions;
    std::vector<std::string> motionKeys;
    f64 spawnX = 0, spawnZ = 0; f32 spawnYaw = 0;
    int playerArch = 0;
    std::string camMode = "third";
    f32 camDist = 6.5f, camHeight = 1.0f, camFov = 60, camSide = 0;
    // 動作遊戲的鏡頭：一開始往下看幾度（弧度，負的是往下）、跟隨的快慢（0＝黏著玩家）、看向玩家前方幾公尺、衝刺時視角多幾度
    f32 camPitch0 = -0.22f, camFollow = 0, camLead = 0, camRushFov = 0;
    bool flashlight = false; f32 flashPower = 30, flashRange = 30, flashSpread = 0.6f; Vec3 flashColor{1.0f, 0.95f, 0.86f};
    // recipe：用來把 "marker" 換成座標；meshes=false：只要規則，不長人物模型（伺服器用）
    bool build(const Json& pack, const WorldRecipe* recipe, std::string* err, bool meshes = true, bool keepCharacters = false);
    bool addCharacter(const Json& pack, size_t i, std::string* err, bool meshes);      // 分段載入：一次長一個人物
};

struct Game {
    Gfx* gfx = nullptr;
    GameDef def;
    World world;
    Sim sim;
    bool remote = false;          // 模擬在伺服器
    bool ready = false, started = false;
    Snapshot prev, cur;
    f64 acc = 0, time = 0;
    f32 camYaw = 0, camPitch = -0.22f, shake = 0, aimBlend = 0;
    Camera cam;                   // 相對繪圖原點
    f64 camX = 0, camZ = 0; f32 camY = 2;
    f64 camTX = 0, camTZ = 0; f32 camTY = 0, camGroundY = 0, rushBlend = 0, viewAspect = 1.6f; bool camSnap = true;   // 跟隨用：鏡頭看的那一點（會慢慢追上玩家）
    Hud hud;
    std::string hudMove;          // 玩家正在出的招式（名字；沒有出招是空的）——平台層拿去顯示招式名
    std::vector<Sfx> sfx;
    Input lastInput;
    int quality = 2;
    // 飛越測試：鏡頭不跟玩家，用固定速度直線飛過世界（量串流跟不跟得上）。flySpeed 0＝關
    f32 flySpeed = 0, flyYaw = 0, flyAbove = 20, flyY = 0; f64 flyDist = 0, flyX = 0, flyZ = 0; int flyHoles = 0, flyMaxPending = 0; bool flyOn = false, flyArmed = false;   // flyArmed：起點附近都載入完了才開始飛、開始算破洞
    bool bot = false;             // 自動操作：自己找最近的敵人打（測試遊戲玩不玩得通用）
    f32 botT = 0; int botN = 0; u16 botTarget = 0xffff;
    f64 botAX = 0, botAZ = 0; f32 botStuckT = 0, botEscape = 0, botEscapeDir = 1;      // 脫困用：多久沒前進、正在退開的剩餘時間
    void autopilot(PadState& pad, f32 dt);
    struct Stats { f32 simMs = 0, animMs = 0, worldMs = 0; int ents = 0, drawn = 0; } stats;

    bool load(Gfx* g, const std::string& packJson, std::string* err);
    // 分段載入（瀏覽器用，每一步之間可以更新畫面）：loadBegin 之後一直呼叫 loadStep，回傳進度 0…1；1＝好了，<0＝失敗
    bool loadBegin(Gfx* g, const std::string& packJson, std::string* err);
    f32 loadStep(std::string* err);
    Json loadPack_; bool loading_ = false; size_t propsWarm_ = 0;
    void frame(f32 dt, const PadState& pad, int w, int h, GLuint target = 0);
    void applySnapshot(const Snapshot& s);
    void restart();
    void setHero(int k);          // 換成 def.heroes 的第 k 位（開場選角，或玩到一半換人）
    int hero() const;             // 現在是第幾位
    f32 jumpHeld = -1; bool jumpDash = false;      // 「按住跳躍鍵＝衝刺」的計時

    // ---- 內部 ----
    struct View {
        u16 id = 0; u8 arch = 0, clipSeq = 255; bool seen = false, fresh = true;
        Animator anim;
        f64 x = 0, z = 0; f32 y = 0, yaw = 0;
        f32 fade = 0, dead = 0, hitT = 0, see = 1;       // see：擋住鏡頭看玩家的視線時淡掉（1＝完全看得到）
        M34 skin[B_COUNT];
        int skip = 0;
        Vec3 trailA[10], trailB[10]; int trailN = 0;
        Vec3 muzzle; bool hasMuzzle = false;
    };
    std::unordered_map<u16, View> views;
    struct Spark { Vec3 p, v; f32 life, max, size; Vec3 color; int shape; f32 grow = 0, gravity = 9; bool flat = false; };
    std::vector<Spark> sparks;
    struct Tracer { Vec3 a, b; f32 life; Vec3 color; };
    std::vector<Tracer> tracers;
    struct Flash { Vec3 p; f32 life; Vec3 color; f32 range; };
    std::vector<Flash> flashes;
    std::vector<MeshId> charMesh, charLod, charFar;
    MeshId viewWeapon = 0xffffffffu;      // 第一人稱手上的武器
    Vec3 viewMuzzle, viewMuzzleNow; bool viewMuzzleOk = false;
    f32 viewKick = 0, viewBob = 0, viewDip = 0;
    void updateCamera(f32 dt, const PadState& pad, const EntSnap* me, f32 alpha);
    void drawEntities(f32 dt, f32 alpha, f32 aspect);
    void handleEvents(const Snapshot& s);
    const EntSnap* findEnt(const Snapshot& s, u16 id) const;
};

}  // namespace mo
