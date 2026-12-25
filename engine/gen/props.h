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
// 檢查一份道具規格：建得出來嗎（建不出來回 false、原因在 err）；有沒有寫了卻沒被用到的欄位（多半是拼錯，放進 warn，每項是「路徑：說明」）。
// tris 回傳三角形數
bool lintProp(const Json& spec, std::vector<std::string>& warn, std::string* err = nullptr, size_t* tris = nullptr);
bool isWeapon(const std::string& type);
// 遠距離用的低面數版本：先請生成器自己做一份簡化的（"lod": 1：樹少一層枝、葉子少而大…），省不到四分之一就改用減面。
// far 是更遠的第三級（"lod": 2），不需要就不給
void propLod(const Json& spec, const Mesh& full, Mesh& lod, Mesh* far = nullptr);

// ── 內部：各種類的生成器（由 buildProp 呼叫）──
struct Mesher;
bool buildModel(const Json& spec, Mesh& out, PropInfo& info, std::string* err);                 // "model"：零件＋修改器（model.cpp）
void buildTree(Mesher& m, const Json& spec, PropInfo& info, const std::string& type);         // tree／pine／bush（flora.cpp）

}  // namespace mo
