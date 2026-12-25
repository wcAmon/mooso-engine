// 網格與造型工具。所有形狀都由程式算出來：車削、管線、放樣、倒角方塊、擠出、葉片、距離場長曲面。
// 每個頂點自己帶顏色、遮蔽、材質種類、粗糙度、金屬度、骨頭權重，所以一個物件（甚至一整個角色）畫一次就完成，不需要貼圖。
#pragma once
#include <functional>
#include <vector>

#include "../core/math.h"

namespace mo {

// 材質種類。著色器照種類加細節（布的絨光、皮膚透光、木紋、石頭的顆粒…），見 gfx/shaders
enum Kind : u8 {
    K_PLAIN = 0, K_CLOTH, K_SKIN, K_HAIR, K_LEATHER, K_STEEL, K_GOLD, K_GLOW, K_CHAIN, K_SILK, K_GLOSS,
    K_WOOD, K_STONE, K_GROUND, K_LEAF, K_BARK, K_SNOW, K_GLASS, K_WATER, K_CONCRETE, K_TILE, K_RUST, K_GRASS, K_SAND, K_COUNT
};
const char* kindName(u8 k);
int kindByName(const char* s);   // 找不到回 -1

struct Vtx {
    Vec3 p, n;
    Rgb8 c;
    u8 ao = 255;
    u8 kind = K_PLAIN, rough = 150, metal = 0, param = 0;   // param：葉草＝受風程度；發光＝亮度（×16/255）
    u8 j[4] = {0, 0, 0, 0}, w[4] = {255, 0, 0, 0};
};

struct Mesh {
    std::vector<Vtx> v;
    std::vector<u32> idx;
    bool twoSided = false;             // 兩面都畫（薄片：披風、葉子）
    Aabb bounds() const { Aabb b; for (auto& x : v) b.add(x.p); return b; }
    size_t tris() const { return idx.size() / 3; }
    void append(const Mesh& o, const Mat4* m = nullptr, int bone = -1);
    void flip();                       // 裡外翻面
    void recomputeNormals(f32 hardDeg = 180);   // 夾角小於 hardDeg 的相鄰面共用法線
    void weld(f32 eps = 1e-4f);        // 位置、法線、顏色、材質都一樣的頂點合併
};

// 減面：把三角形數降到 target 個左右（二次誤差法，和 Blender 的 Decimate › Collapse 相同）。
// 只把頂點併到相鄰的頂點，所以顏色、材質、骨頭權重不變；會避開讓面翻過來的合併、保住開口的邊緣。
// maxError：容許的形狀誤差（相對於物件大小，例如 0.02＝2%），超過就停，所以結果可能比 target 多。回傳剩下幾個三角形
size_t decimate(Mesh& m, size_t target, f32 maxError = 1e9f);

// 顯示卡用的頂點：32 位元組
struct GpuVtx {
    f32 p[3];
    i8 n[4];
    u8 c[4];     // rgb（sRGB）、遮蔽
    u8 m[4];     // 種類、粗糙度、金屬度、參數
    u8 j[4];
    u8 w[4];
};
void packVerts(const Mesh& m, std::vector<GpuVtx>& out);

struct Mesher;
struct MeshSurfOpt { bool loop = false, flip = false; std::function<f32(f32, f32)> ao; std::function<Rgb8(f32, f32, Vec3)> color; };
struct MeshLatheOpt { int seg = 24; f32 hard = 38, a0 = 0, a1 = TAU; std::function<f32(f32, f32)> flute; std::function<Rgb8(f32, f32)> color; };
struct MeshTubeOpt { int seg = 8, div = 0, cap = 2; f32 squash = 1; Vec3 up = Vec3(0); std::function<Rgb8(f32, f32)> color; };
struct MeshSection { f32 y, rx, rz, ox = 0, oz = 0, sq = 2; };
struct MeshSdfOpt { f32 ao = 1; std::function<Rgb8(Vec3, Vec3)> color; std::function<void(Vec3, Vec3, Mesher&)> material; };

struct Mesher {
    Mesh out;
    Mat4 m;
    bool flipped = false;
    Rgb8 c = {200, 200, 200};
    u8 kind = K_PLAIN, rough = 150, metal = 0, param = 0;
    u8 bj[4] = {0, 0, 0, 0}, bw[4] = {255, 0, 0, 0};
    std::function<void(Vec3, u8*, u8*)> skin;   // 依位置給權重（距離場身體用）；有設就蓋過 bone()
    struct Saved { Mat4 m; bool f; };
    std::vector<Saved> stack;

    Mesher& col(Rgb8 x) { c = x; return *this; }
    Mesher& col(u32 hex) { c = hexrgb(hex); return *this; }
    Mesher& mat(u8 k, f32 r = 0.6f, f32 me = 0, f32 pa = 0) { kind = k; rough = (u8)(msat(r) * 255); metal = (u8)(msat(me) * 255); param = (u8)(msat(pa) * 255); return *this; }
    Mesher& glow(u32 hex, f32 power = 3) { c = hexrgb(hex); kind = K_GLOW; rough = 255; metal = 0; param = (u8)(msat(power / 16) * 255); return *this; }
    Mesher& bone(int i) { bj[0] = (u8)i; bj[1] = bj[2] = bj[3] = 0; bw[0] = 255; bw[1] = bw[2] = bw[3] = 0; return *this; }
    Mesher& bone2(int a, int b, f32 wb) { bj[0] = (u8)a; bj[1] = (u8)b; bj[2] = bj[3] = 0; bw[1] = (u8)(msat(wb) * 255); bw[0] = 255 - bw[1]; bw[2] = bw[3] = 0; return *this; }
    Mesher& push() { stack.push_back({m, flipped}); return *this; }
    Mesher& pop() { m = stack.back().m; flipped = stack.back().f; stack.pop_back(); return *this; }
    Mesher& apply(const Mat4& x) { m = m * x; return *this; }
    Mesher& move(f32 x, f32 y = 0, f32 z = 0) { return apply(mtranslate({x, y, z})); }
    Mesher& move(Vec3 t) { return apply(mtranslate(t)); }
    Mesher& rx(f32 a) { return apply(mrx(a)); }
    Mesher& ry(f32 a) { return apply(mry(a)); }
    Mesher& rz(f32 a) { return apply(mrz(a)); }
    Mesher& rotq(Quat q) { return apply(mrot(q)); }
    Mesher& size(f32 x, f32 y, f32 z) { if (x * y * z < 0) flipped = !flipped; return apply(mscale({x, y, z})); }
    Mesher& size(f32 s) { return size(s, s, s); }
    // 只在 fn 裡套用這個位移旋轉
    template <class F> Mesher& at(Vec3 p, Quat q, F fn) { push(); apply(mtrs(p, q, Vec3(1))); fn(*this); return pop(); }

    Vec3 nrm(Vec3 n) const;     // 不等比縮放時法線用反轉置
    u32 v(Vec3 p, Vec3 n, f32 ao = 1);
    u32 v(Vec3 p, Vec3 n, f32 ao, Rgb8 cc);
    Mesher& tri(u32 a, u32 b, u32 cc) { if (flipped) { out.idx.push_back(a); out.idx.push_back(cc); out.idx.push_back(b); } else { out.idx.push_back(a); out.idx.push_back(b); out.idx.push_back(cc); } return *this; }
    Mesher& quad(u32 a, u32 b, u32 cc, u32 d) { return tri(a, b, cc).tri(a, cc, d); }

    // 參數曲面：fn(u, v) → 位置，u、v 都是 0～1，法線自動算。loop：u 方向頭尾相接
    typedef mo::MeshSurfOpt SurfOpt;
    Mesher& surf(const std::function<Vec3(f32, f32)>& fn, int nu, int nv, const SurfOpt& o = {});
    // 車削：輪廓 [(半徑, 高)…] 由下往上，繞 Y 軸轉一圈。轉折大於 hard 度的地方保持銳利
    typedef mo::MeshLatheOpt LatheOpt;
    Mesher& lathe(const std::vector<Vec2>& profile, const LatheOpt& o = {});
    Mesher& cyl(f32 r, f32 h, int seg = 20, f32 bevel = 0.02f, f32 r2 = -1);   // 底在 y=0
    Mesher& cone(f32 r, f32 h, int seg = 16) { return lathe({{0, 0}, {r, 0}, {0, h}}, {seg}); }
    Mesher& ball(f32 rx_, f32 ry_ = -1, f32 rz_ = -1, int seg = 18, int rings = 12);
    Mesher& torus(f32 R, f32 r, int seg = 32, int s2 = 8);
    Mesher& box(f32 w, f32 h, f32 d, f32 bevel = 0.03f);                       // 中心在原點
    Mesher& slab(Vec3 lo, Vec3 hi, f32 bevel = 0);                              // 兩個角給定的方塊
    // 管線：沿路徑長出圓管。radius(t) 的 t 是 0～1。cap：0 不封、1 平頭、2 圓頭。squash：斷面壓扁的比例
    typedef mo::MeshTubeOpt TubeOpt;
    Mesher& tube(std::vector<Vec3> pts, const std::function<f32(f32)>& radius, const TubeOpt& o = {});
    Mesher& tube(const std::vector<Vec3>& pts, f32 radius, const TubeOpt& o = {}) { return tube(pts, [radius](f32) { return radius; }, o); }
    // 放樣：一層一層的橫切面 {高, 半寬, 半深, x 偏移, z 偏移, 方正度(2=橢圓,越大越方)}，中間用平滑曲線接
    typedef mo::MeshSection Section;
    Mesher& loft(const std::vector<Section>& sec, int seg = 24, int div = 4, bool cap = true);
    // 圈放樣：每一圈都是一串點（點數相同），相鄰兩圈接起來。從外側看逆時針才朝外
    Mesher& rings(const std::vector<std::vector<Vec3>>& rs, bool close = true, bool cap = false, f32 hardDeg = 50);
    // 把平面輪廓（XY，逆時針）沿 Z 擠出厚度 d，邊緣倒角
    Mesher& extrude(std::vector<Vec2> poly, f32 d, f32 bevel = 0.02f);
    // 一片葉子（兩個三角形），法線可以另外給：整團葉子的明暗才會像一顆球
    Mesher& leaf(Vec3 p, Vec3 dir, Vec3 side, f32 length, f32 width, const Vec3* normal = nullptr, f32 ao = 1, f32 fold = 0.18f);
    // 距離場 → 曲面。f(p) 是離表面多遠（內負外正）。遮蔽直接從公式算。color／material 可依位置與法線決定
    typedef mo::MeshSdfOpt SdfOpt;
    Mesher& sdf(const std::function<f32(Vec3)>& f, Vec3 lo, Vec3 hi, f32 step, const SdfOpt& o = {});
    Mesher& add(const Mesh& o, int bone = -1) { out.append(o, &m, bone); return *this; }
};

// 距離場的基本零件
namespace sd {
inline f32 ball(Vec3 p, Vec3 c, f32 r) { return len(p - c) - r; }
f32 ell(Vec3 p, Vec3 c, Vec3 r);                                   // 橢球（近似）
f32 cap(Vec3 p, Vec3 a, Vec3 b, f32 ra, f32 rb);                   // 兩端粗細不同的膠囊
f32 box(Vec3 p, Vec3 c, Vec3 half, f32 r = 0.05f);                 // 圓角方塊
inline f32 uni(f32 a, f32 b, f32 k = 0.05f) { f32 h = mmax(k - mabs(a - b), 0.0f) / k; return mmin(a, b) - h * h * k * 0.25f; }   // 融合
inline f32 sub(f32 a, f32 b, f32 k = 0.05f) { f32 h = mmax(k - mabs(a + b), 0.0f) / k; return mmax(a, -b) + h * h * k * 0.25f; }  // 挖掉
}  // namespace sd

// 齒輪輪廓（給 extrude 用）
std::vector<Vec2> gearProfile(int teeth, f32 radius, f32 depth, f32 width = 0.5f);
// Catmull-Rom 曲線上 t（0～1）的位置
Vec3 spline(const std::vector<Vec3>& p, f32 t);

}  // namespace mo
