// 程式化道具：武器與場景物件。全部由參數（JSON）長出來，不讀任何模型檔。
// 武器的座標：握點在原點，刀身／槍桿沿 +Y，刀刃朝 -Z；槍械的槍管沿 -Z、握把朝 -Y。
// 場景物件的座標：底部中心在原點，+Y 向上。
#pragma once
#include <string>

#include "../core/json.h"
#include "mesh.h"

namespace mo {

struct PropInfo {
    f32 reach = 0;          // 武器：握點到尖端的距離
    bool twoHanded = false;
    f32 offhand = 0;        // 另一隻手握在哪（沿 +Y，離握點多遠；0＝不握）
    Vec3 muzzle;            // 槍口位置（槍械）
    Aabb box;               // 碰撞用的外框（場景物件）
    bool solid = true;      // 會不會擋路
    Rgb8 albedo{128, 128, 128};   // 反射光用的平均顏色
    f32 emissive = 0;
};
// spec 至少要有 "type"；回傳 false 表示沒有這種東西（err 會列出可用的種類）
bool buildProp(const Json& spec, Mesh& out, PropInfo* info = nullptr, std::string* err = nullptr);
const char* propTypes();    // 所有種類，逗號分隔

}  // namespace mo
