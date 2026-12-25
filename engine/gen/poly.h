// 多邊形網格與「修改器」：細分曲面（Catmull-Clark，含摺邊）、依角度平滑法線、外殼、位移、遮蔽烘焙、減面。
// 做法和 Blender 的修改器堆疊相同：先用很少的面做出控制網格，再一層一層加工成最後的樣子。
// 這裡的網格以四邊形為主（細分才會乾淨）；顏色與材質記在「面」上，所以色塊的邊界是銳利的。
#pragma once
#include <functional>
#include <vector>

#include "mesh.h"
#include "skeleton.h"

namespace mo {

struct PSkin {
    u8 j[4] = {0, 0, 0, 0};
    f32 w[4] = {1, 0, 0, 0};
    void one(int bone) { j[0] = (u8)bone; j[1] = j[2] = j[3] = 0; w[0] = 1; w[1] = w[2] = w[3] = 0; }
    void two(int a, int b, f32 wb) { j[0] = (u8)a; j[1] = (u8)b; j[2] = j[3] = 0; w[0] = 1 - wb; w[1] = wb; w[2] = w[3] = 0; }
};
// 好幾組權重照比例混合（細分、沿邊滑動時用）
struct PSkinAcc {
    f32 w[B_COUNT];
    PSkinAcc() { for (auto& x : w) x = 0; }
    void add(const PSkin& s, f32 k) { for (int i = 0; i < 4; i++) if (s.w[i] != 0) w[s.j[i]] += s.w[i] * k; }
    void add(int bone, f32 k) { w[bone] += k; }
    PSkin get() const;                      // 留最重的四根，重新正規化
};
PSkin skinLerp(const PSkin& a, const PSkin& b, f32 t);

struct PMat {
    Rgb8 c{200, 200, 200};
    u8 kind = K_PLAIN, rough = 150, metal = 0, param = 0;
    f32 hard = 180;                         // 相鄰兩面夾角超過這個角度就不共用法線（180＝全部平滑）
    bool twoSided = false;                  // 薄片：背面也畫（輸出時另外補一份翻過來的面）
    f32 aoScale = 1;
};

struct PVert {
    Vec3 p;
    PSkin s;
    i32 src = -1;                           // 這個頂點是從身體控制網格的哪個頂點來的（外殼用；-1＝不是）
    f32 ao = 1;
    f32 tint = 1;                           // 顏色的明暗倍率（髒污、磨損）
    f32 a = 0, b = 0;                       // 兩個自由參數，細分時跟著內插（沿著衣襬的位置、花紋的座標…）
};
struct PFace {
    u32 v[4] = {0, 0, 0, 0};
    u8 n = 4;                               // 3 或 4
    u16 mat = 0;
    u32 root = 0;                           // 細分前是哪一個面（隱藏被衣服蓋住的皮膚用）
    bool hidden = false;
};

struct PolyMesh {
    std::vector<PVert> v;
    std::vector<PFace> f;
    std::vector<PMat> mats;
    struct Crease { u32 a, b; f32 s; };     // 摺邊：s≥9 永遠銳利；1～3 是「半銳利」，細分幾次之後才變圓
    std::vector<Crease> creases;

    // 法線的面積加權（Blender 的 Weighted Normal）：0＝只照夾角；越大，大面越能「拉住」共用的法線。
    // 倒角之後設成 2：大的平面保持平整，明暗的過渡全部落在窄窄的倒角帶上，看起來像真的圓角
    f32 normalWeight = 0;

    u16 mat(const PMat& m) { mats.push_back(m); return (u16)(mats.size() - 1); }
    u32 vert(Vec3 p, const PSkin& s, i32 src = -1) { PVert x; x.p = p; x.s = s; x.src = src; v.push_back(x); return (u32)(v.size() - 1); }
    void quad(u32 a, u32 b, u32 c, u32 d, u16 m) { PFace q; q.v[0] = a; q.v[1] = b; q.v[2] = c; q.v[3] = d; q.n = 4; q.mat = m; q.root = (u32)f.size(); f.push_back(q); }
    void tri(u32 a, u32 b, u32 c, u16 m) { PFace q; q.v[0] = a; q.v[1] = b; q.v[2] = c; q.n = 3; q.mat = m; q.root = (u32)f.size(); f.push_back(q); }
    void crease(u32 a, u32 b, f32 s = 9) { creases.push_back({a, b, s}); }
    void append(const PolyMesh& o);
    void flip();
    void transform(const Mat4& m);
    // 一圈一圈接起來（每圈點數相同；從外側看逆時針才朝外）。loop：每一圈頭尾相接。capA/capB：頭尾封口。回傳第一個新頂點的編號
    u32 rings(const std::vector<std::vector<Vec3>>& rs, const PSkin& s, u16 m, bool loop = true, bool capA = false, bool capB = false);

    // ── 基本形狀（都回傳第一個新頂點的編號；面一律朝外）──
    u32 box(Vec3 lo, Vec3 hi, u16 m, int sx = 1, int sy = 1, int sz = 1);     // 每個方向可以分段：彎曲、位移時才有頂點可以動
    u32 sphere(Vec3 c, Vec3 r, int seg, u16 m);                                // 方塊球：全部是四邊形，適合再細分或位移
    // 車削：輪廓 (半徑, 高) 由下往上，繞 Y 軸轉一圈；半徑 0 的端點收成一個點，否則那一端是開口
    u32 lathe(const std::vector<Vec2>& profile, int seg, u16 m);
    // 把 XY 平面上的輪廓（逆時針，可以是凹的）從 z0 擠到 z1
    u32 extrude(const std::vector<Vec2>& outline, f32 z0, f32 z1, u16 m);
    // 沿路徑掃出管子：radius(t)，t 是 0～1。seg＝斷面幾邊。squash＝斷面壓扁的比例。回傳值之後每 seg 個頂點是一圈
    u32 sweep(const std::vector<Vec3>& path, const std::function<f32(f32)>& radius, int seg, u16 m, bool capA = true, bool capB = true, f32 squash = 1);
    u32 grid(Vec3 o, Vec3 ux, Vec3 uz, int nx, int nz, u16 m);                 // 一片分格的平面，法線是 cross(uz, ux)

    // ── 修改器 ──
    void subdivide(int levels = 1);         // Catmull-Clark 細分；邊界與摺邊保持形狀
    // 細分會讓形狀往內縮（六邊形的手臂會細掉一成多）。先把控制點往外推，讓細分後的曲面剛好通過原本的頂點
    void fitLimit(int iters = 3);
    // 沿著純量場的等值線 f = iso 把網格切開：跨過等值線的邊在交點加一個頂點，面跟著分成兩邊（像 Blender 的 Loop Cut，但可以沿任意的場）。
    // f 是每個頂點的值，新頂點的值是 iso（函式會把 f 加長）。離 iso 不到 snap 的頂點直接算在線上，不另外切。
    // allow(a, b)：這條邊可不可以切。onNew(新頂點, a, b, t)：讓呼叫端內插自己的資料。回傳新增的頂點數
    int cut(std::vector<f32>& f, f32 iso, const std::function<bool(u32, u32)>& allow = nullptr, const std::function<void(u32, u32, u32, f32)>& onNew = nullptr, f32 snap = 0.02f);
    void solidify(f32 thick, u16 innerMat = 0xffff);   // 把開口的薄殼加上厚度（往內長出一層再把邊緣接起來）
    // 倒角：相鄰兩面夾角超過 angleDeg 的邊削掉 width 寬（一段式；配合 normalWeight 就有圓角的明暗）。
    // 做法：每個面在銳利邊那一側往內縮，邊上補一條四邊形、三條以上銳利邊交會的角補一塊多邊形。開口的邊不倒角
    void bevel(f32 width, f32 angleDeg = 30);
    // 把夾角超過 angleDeg 的邊標成摺邊（細分時保持銳利；sharp 1～3 是半銳利，會留下小圓角）
    void creaseByAngle(f32 angleDeg, f32 sharp = 9);
    void compact();                                     // 拿掉沒有任何面用到的頂點
    void displace(const std::function<f32(const PVert&, Vec3 n)>& fn);   // 沿法線推出去 fn 公尺
    void deform(const std::function<Vec3(Vec3)>& fn);                      // 每個頂點搬到 fn(p)：彎曲、扭轉、收細都用它
    // 風化：依表面的凹凸上色。凸出來的邊角磨亮（wear，0～1），凹進去的縫積灰變暗（dirt，0～1）；
    // 再用噪聲讓每一處程度不同（noiseScale＝斑塊大小的倒數，0＝不加）。結果乘進每個頂點的 tint。
    // 來源是 Blender 的 Pointiness／Bevel 遮罩加 Ambient Occlusion 髒污的做法
    void weather(f32 wear, f32 dirt, f32 noiseScale = 0, u32 seed = 1);
    f32 volume() const;                                 // 封閉網格的體積；面朝外時是正的（檢查方向用）
    void smooth(int iters = 1, f32 k = 0.5f);           // 拉普拉斯平滑（邊界不動）
    void vertexNormals(std::vector<Vec3>& n) const;     // 每個頂點的平滑法線（面積加權）
    // 轉成畫圖用的三角網格：依材質的 hard 角度與摺邊決定哪些邊是銳利的。hidden 的面不輸出
    void toMesh(Mesh& out) const;
    size_t faces() const { return f.size(); }
};

// 射線查詢用的三角形樹（BVH）
struct RayScene {
    struct Node { Vec3 lo, hi; u32 left, count; };
    std::vector<Node> nodes;
    std::vector<u32> tri, idx;
    std::vector<Vec3> pos, cen;
    void build(const Mesh& m);
    void build(const PolyMesh& m);          // 不含 hidden 的面
    f32 hit(Vec3 o, Vec3 d, f32 tmin, f32 tmax, bool* back = nullptr) const;   // 最近的交點離 o 多遠；沒有就回 tmax。back：打到的是不是背面
    void finishScene() { finish(); }        // 自己填好 pos、idx 之後呼叫
private:
    void finish();
    u32 split(u32 a, u32 n);
};
// 烘焙環境遮蔽：每個頂點朝外射 rays 條線，只算 maxDist 內被擋住的（摺縫、甲片底下、腋下）。strength 0～1。
// 桌機上用多執行緒；結果乘進每個頂點的 ao。
void bakeAo(Mesh& m, int rays = 64, f32 maxDist = 0.3f, f32 strength = 1.0f);
void bakeAo(PolyMesh& m, int rays = 64, f32 maxDist = 0.3f, f32 strength = 1.0f);
// 場景物件用。和 bakeAo 不同的地方：
// ・多一片 y = groundY 的地面一起擋光（ground），物件貼地的地方才會暗下去
// ・不在頂點上取樣，而是在周圍每個面往裡縮一點的地方取樣；取樣點埋在別的零件裡就不算。
//   場景物件常常是好幾個零件互相穿插（木板插在邊框裡），直接在頂點上取樣會整片烘成全黑
// skipKinds 是不重算的材質種類（位元遮罩，例如葉子自己已經給了明暗）
void bakeAoGround(Mesh& m, f32 groundY, int rays = 48, f32 maxDist = 0.6f, f32 strength = 0.85f, u32 skipKinds = 0, bool ground = true);

}  // namespace mo
