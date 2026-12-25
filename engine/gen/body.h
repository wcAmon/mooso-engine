// 程式化人物：距離場身體（圓錐膠囊＋橢球，平滑融合）→ 服裝一層一層疊上去 → 曲面網格 → 自動蒙皮。
// 每一層服裝是「蓋住哪些身體部位的哪一段，往外長多厚」，所以袖長、褲長、露肩、露腿都只是數字。
#pragma once
#include <string>

#include "../core/json.h"
#include "mesh.h"
#include "props.h"
#include "skeleton.h"

namespace mo {

struct Character {
    std::string name;
    BodyShape shape;
    Skeleton sk;
    Mesh mesh, lod, far;         // 綁定姿勢、已蒙皮；lod 是中距離用的低面數版本，far 是很遠與影子用的
    std::string weapon;          // 右手武器的種類（沒有就是空字串）
    PropInfo weaponInfo;
    std::string offWeapon;       // 左手拿的東西
    f32 radius = 0.35f;          // 碰撞半徑
};
// detail：0 群眾（最省）、1 一般、2 主角。規格的欄位見 docs/character.md 或 `mooso describe character`
bool buildCharacter(const Json& spec, Character& out, std::string* err = nullptr);
BodyShape parseBody(const Json& j);
const char* outfitTypes();
const char* hairStyles();

}  // namespace mo
