// 碰撞世界：第 0 層節點的高度格＋實心物（牆的方塊、道具的外框）。不依賴繪圖，伺服器的模擬也用同一份。
#pragma once
#include <functional>
#include <unordered_map>

#include "../gen/props.h"
#include "recipe.h"

namespace mo {

struct RayHit { f32 t = -1; Vec3 n{0, 1, 0}; Rgb8 albedo{128, 128, 128}; f32 emissive = 0; int what = 0; };   // what：0 地面、1 牆或道具

struct Solids {
    struct Solid { f32 cx, cz, hx, hz, c, s, y0, y1; Rgb8 albedo; f32 emissive; u8 flags; };   // 位置相對所在的那一塊；flags 1＝人可以穿過（只擋光與子彈）
    struct Tile {
        i32 nx = 0, nz = 0;
        std::vector<i16> h;
        std::vector<u8> col;
        std::vector<Solid> solids;
        std::vector<u16> cellStart, cellItems;     // 8×8 格，每格有哪些實心物
        f32 hmin = 0, hmax = 0;
    };
    f32 chunk = 64;
    std::unordered_map<u64, Tile> tiles;

    static u64 key(i32 nx, i32 nz) { return (u64)(u32)nx << 32 | (u32)nz; }
    void add(const NodeData& n, const std::function<const PropInfo*(int)>& propInfo);
    void remove(i32 nx, i32 nz) { tiles.erase(key(nx, nz)); }
    void clear() { tiles.clear(); }
    const Tile* at(f64 x, f64 z) const;
    bool has(f64 x, f64 z) const { return at(x, z) != nullptr; }
    bool height(f64 x, f64 z, f32& out) const;       // 這一塊還沒載入回 false
    bool collide(f64& x, f64& z, f32 y, f32 h, f32 r) const;
    bool raycast(f64 ox, f32 oy, f64 oz, Vec3 dir, f32 maxT, RayHit& hit, bool terrain = true) const;
    bool inside(f64 x, f32 y, f64 z) const;          // 這個點在牆或地面裡
};

}  // namespace mo
