// 世界：把節點資料變成畫面與碰撞，並且跟著鏡頭串流。
//   資料從哪來：本機照配方算（setRecipe），或由後端一塊一塊送來（setHeader + request/deliver）。
//   畫什麼：四叉樹，近的用細節點、遠的用粗節點；子節點全部到齊才換上去，所以畫面不會破洞。
//   座標：世界座標用 f64（世界可以很大），畫的時候全部換成相對「繪圖原點」的 f32。
// 第 0 層的節點同時是碰撞世界與反射光世界：角色踩的地、子彈打的牆、探針打的線，都是同一份資料。
#pragma once
#include <functional>
#include <unordered_map>

#include "../gen/props.h"
#include "recipe.h"
#include "solids.h"

namespace mo {

struct World : GiTracer {
    WorldRecipe recipe;
    bool streaming = false;
    std::function<void(int level, i32 nx, i32 nz)> request;      // 串流模式：跟後端要一個節點
    Gfx* gfx = nullptr;
    Solids solids;
    f64 origin[3] = {0, 0, 0};          // 繪圖原點（世界座標）
    f32 split = 1.5f;                   // 離節點多近（幾倍邊長）就換成四個子節點；越大越細
    f32 propDist[4] = {110, 300, 800, 3000};   // 各級道具畫到多遠
    f32 lodDist = 38, farDist = 115;    // 道具離多遠換成低面數版本、再遠換成最省的版本（大的東西照比例晚一點換）
    int maxInFlight = 6, maxNodes = 420;
    struct Stats { int nodes = 0, drawn = 0, pending = 0, built = 0, inst = 0, lights = 0; f32 buildMs = 0; } stats;

    void init(Gfx* g) { gfx = g; }
    bool setRecipe(const Json& j, std::string* err = nullptr);
    bool setHeader(const Json& j, std::string* err = nullptr);
    void deliver(int level, i32 nx, i32 nz, const u8* data, size_t len);
    // 每格呼叫：決定要哪些節點、在時間預算內生成／建網格。回傳鏡頭腳下的第 0 層節點好了沒。
    bool update(f64 camX, f32 camY, f64 camZ, f32 budgetMs = 4.0f);
    void draw(const Camera& camRel, f32 aspect);    // camRel：鏡頭（位置相對繪圖原點）
    Env env(f64 x, f32 y, f64 z, f32 dt);
    void clear();

    bool loaded(f64 x, f64 z) const { return solids.has(x, z); }
    f32 height(f64 x, f64 z) const;     // 還沒載入的地方：本機模式照配方算，串流模式回 0
    bool trace(Vec3 o, Vec3 d, f32 maxT, Vec3 sunDir, Hit& out) override;

    // ---- 內部 ----
    struct PropMesh { MeshId mesh = 0, lod = 0, far = 0; PropInfo info; bool built = false, ok = false; f32 radius = 1; };
    struct Node {
        u8 level = 0, state = 0;        // 0 空、1 等資料、2 有資料等建網格、3 好了
        i32 nx = 0, nz = 0;
        NodeData data;
        MeshId terrain = 0, boxMesh = 0;
        std::vector<Inst> insts;        // 相對節點原點
        u32 lastUsed = 0;
        f32 prio = 0;
        bool sent = false;
    };
    std::unordered_map<u64, Node> nodes;
    std::vector<Node*> selected;
    std::vector<PropMesh> propMeshes;
    u32 frame = 0;
    int inFlight = 0;
    f32 interior_ = 0;
    int interiorZone_ = -1;
    f64 camX_ = 0, camZ_ = 0; f32 camY_ = 0;

    static u64 key(int level, i32 nx, i32 nz) { return (u64)level << 60 | (u64)((u32)(nx + (1 << 29)) & 0x3fffffff) << 30 | (u64)((u32)(nz + (1 << 29)) & 0x3fffffff); }
    Node* find(int level, i32 nx, i32 nz);
    const Node* find(int level, i32 nx, i32 nz) const;
    Node* ensure(int level, i32 nx, i32 nz, f32 prio);
    void visit(int level, i32 nx, i32 nz);
    void build(Node& n);
    void freeNode(Node& n);
    PropMesh& prop(int i);
    f32 zoneW_[8] = {1, 0, 0, 0, 0, 0, 0, 0};
    bool zoneInit_ = false;
};

}  // namespace mo
