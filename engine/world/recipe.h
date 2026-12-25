// 世界配方：整個世界是一份 JSON（地形、分區、要撒什麼東西、建築）。世界本身不存下來，
// 需要哪一塊就照配方算出那一塊的「節點資料」（NodeData）。同一份配方在伺服器與瀏覽器算出來的結果一樣，
// 所以伺服器可以只送節點資料（很小），前端收到後再長出網格。
//
// 世界切成四叉樹：第 0 層的節點是 chunk 公尺見方（預設 64），每往上一層邊長加倍。每個節點的高度格都是 (N+1)×(N+1)。
// 遠的地方用高層的節點（粗），近的用第 0 層（細），接縫用裙邊蓋住。
#pragma once
#include <string>
#include <vector>

#include "../core/json.h"
#include "../gfx/render.h"

namespace mo {

const int NODE_N = 32;                       // 每個節點每邊幾格
const f32 HEIGHT_UNIT = 0.02f;               // 高度以 2 cm 為單位存成 i16（±655 m）

struct NodeInst { u16 prop = 0; u8 cls = 0; f32 x = 0, y = 0, z = 0, yaw = 0, scale = 1; u32 seed = 0; };   // 位置相對節點的原點
struct NodeBox { Vec3 lo, hi; Rgb8 color{150, 150, 150}; u8 kind = K_CONCRETE; u8 flags = 0; f32 emissive = 0; };
enum { BOX_NOCOLLIDE = 1, BOX_NOTOP = 2, BOX_NOBOTTOM = 4, BOX_CEILING = 8 };
struct NodeLight { Vec3 pos; f32 range = 8; Vec3 color{1, 1, 1}; Vec3 dir{0, -1, 0}; f32 inner = 0, outer = 0; };

struct NodeData {
    u8 level = 0;
    i32 nx = 0, nz = 0;
    std::vector<i16> h;                     // (N+1)²
    std::vector<u8> col;                    // (N+1)² × 4：顏色＋材質種類
    std::vector<i8> slope;                  // (N+1)² × 2：往 +x、+z 的坡度 ×32（算法線用；跨節點也連續）
    std::vector<NodeInst> inst;
    std::vector<NodeBox> boxes;
    std::vector<NodeLight> lights;
    u8 zoneW[8] = {255, 0, 0, 0, 0, 0, 0, 0};   // 節點中心各分區的比重
    f32 hmin = 0, hmax = 0;
    f32 heightAt(int ix, int iz) const { return h[(size_t)iz * (NODE_N + 1) + ix] * HEIGHT_UNIT; }
};
// 節點資料 ↔ 位元組（串流用）
void encodeNode(const NodeData& n, std::vector<u8>& out);
bool decodeNode(const u8* data, size_t len, NodeData& out);
std::string base64(const u8* data, size_t n);
bool unbase64(const std::string& s, std::vector<u8>& out);

// variants：同一條規則有幾種長相（道具表裡連續的幾項，種子不同），每一棵照自己的雜湊挑一種。spacing：兩個之間至少隔多遠（相對於平均間距）
struct ScatterRule {
    u16 prop = 0; u8 cls = 0, variants = 1;
    f32 density = 0.001f, scaleMin = 0.8f, scaleMax = 1.25f, slopeMax = 0.6f, clump = 0, hMin = -1e9f, hMax = 1e9f, spacing = 0.57f;
    bool onFlat = false;        // 整平的地方（flatten、營地、戰場）也長：給草、碎石這種不擋路的東西用；室內照樣不長
};
struct Zone {
    std::string name;
    Env env;
    Rgb8 ground{96, 110, 62}, ground2{120, 112, 70}, rock{110, 104, 96};
    u8 groundKind = K_GRASS;
    u8 wet = 0;                              // 地面濕的程度 0～7（雨後的石板路）
    f32 amplitude = 1, roughness = 1;
    std::vector<ScatterRule> scatter;
};
struct Region { int zone = 0; f64 x = 0, z = 0; f32 radius = 500, blend = 200; };
struct Flatten { f64 x = 0, z = 0; f32 radius = 60, blend = 40, height = 0; bool keepHeight = false; f32 hx = 0, hz = 0; };   // hx,hz>0：矩形
struct Rooms {                               // 格子地圖的室內建築
    f64 x = 0, z = 0;                        // 左上角（最小 x、最小 z）
    f32 cell = 3, height = 3.2f, floorY = 0;
    bool roof = true;
    int w = 0, d = 0;
    std::vector<std::string> grid;
    Rgb8 wall{176, 180, 178}, floor{138, 142, 146}, ceil{170, 172, 170};
    u8 wallKind = K_CONCRETE, floorKind = K_TILE;
    u8 wet = 0;                              // 地板濕的程度 0～7（越濕越亮、倒影越清楚）
    Vec3 lampColor{62, 58, 50};
    f32 lampRange = 13;
    int zone = -1;                           // 走進去時用哪個分區的環境（-1 不換）
    char at(int ix, int iz) const { return ix < 0 || iz < 0 || iz >= d || ix >= w ? ' ' : grid[iz][ix]; }
};
struct Placed { u16 prop = 0; u8 cls = 2; f64 x = 0, z = 0; f32 yaw = 0, scale = 1, lift = 0; Vec3 light{0, 0, 0}; f32 lightRange = 0, lightY = 2; };

struct Marker { char c; f64 x, z; };            // 室內地圖上的數字 0–9：出生點、目標點（遊戲包用 "marker": "1" 指到這裡）
struct WorldRecipe {
    u32 seed = 1;
    f32 chunk = 64;
    int levels = 5;                          // 四叉樹幾層；世界的邊長 = chunk << (levels-1) 的整數倍，由 extent 決定
    f64 extent = 2048;                       // 世界從 -extent 到 +extent（公尺）
    f32 base = 0, amplitude = 26, scale = 340, ridged = 0.25f, warp = 40;
    int octaves = 5;
    f32 edgeFall = 0;                        // 世界邊緣往下沉成海（0 不沉）
    std::vector<Zone> zones;
    std::vector<Region> regions;
    std::vector<Flatten> flats;
    std::vector<Rooms> rooms;
    std::vector<Placed> placed;
    std::vector<Json> props;                 // 道具表：撒的東西、擺的東西都是這裡的編號
    Json models;                             // 具名的物件（world.models）：道具規格寫 {"type": "名字"} 就換成它
    Vec3 spawn{0, 0, 0};
    std::vector<Marker> markers;

    bool load(const Json& j, std::string* err = nullptr);
    Json header() const;                     // 串流模式給前端的那一份（道具表、分區的環境，不含地形參數）
    bool loadHeader(const Json& j, std::string* err = nullptr);
    f32 height(f64 x, f64 z) const;          // 地面高度
    void zoneWeights(f64 x, f64 z, f32* w8) const;
    const Rooms* roomsAt(f64 x, f64 z) const;
    void generate(int level, i32 nx, i32 nz, NodeData& out) const;
    f64 nodeSize(int level) const { return (f64)chunk * (f64)(1 << level); }
    int propIndex(const Json& spec);         // 道具規格 → 編號（沒有就加進表裡）
    // 把具名的物件換成它的配方（規格裡的其他欄位蓋在上面，例如換 seed、color）；物件裡的 prop 零件、scatter 的零件也照樣換
    Json resolveProp(const Json& spec, int depth = 0) const;
    void resolveParts(Json& parts, int depth) const;
};

}  // namespace mo
