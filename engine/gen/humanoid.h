// 人形：不是「穿衣服的人」的角色——機關人、魔像、木偶、骷髏。
// 做法和人物一樣從 Kimodo 的骨架與體態出發：先照身材參數長出樣板身體，量出每一段肢體的粗細、軀幹每個高度的寬與厚，
// 再照這些尺寸長出一塊一塊的零件，每一塊剛性綁在一根骨頭上。所以身高、肩寬、四肢粗細這些體態參數一樣有效，
// 動作（含 Kimodo 鍛造的全身動作）、武器、服裝也都共用。
#pragma once
#include <string>
#include <vector>

#include "../core/json.h"
#include "mesh.h"
#include "skeleton.h"

namespace mo {

struct BodyMeasure {
    const Skeleton* sk = nullptr;
    BodyShape sh;
    f32 u = 1;                  // 相對標準身體（1.78 m）的大小
    f32 hu = 0.26f;             // 下巴到頭頂
    f32 handK = 1;              // 手掌的大小
    int detail = 1;
    Vec3 headC, palm[2];
    f32 yS[6] = {0, 0, 0, 0, 0, 0};   // 軀幹鏈座標 0～5 的高度：頭頂、下巴、脖子根、胸廓下緣、骨盆上緣、胯下
    std::vector<Vec3> p;        // 樣板身體的頂點（照體態變形之後）
    std::vector<u8> chain;      // 每個頂點在哪一條鏈：0 軀幹、1／2 左右手臂、3／4 左右腿
    std::vector<f32> co;        // 沿著那條鏈的位置（手臂：0 肩 1 肘 2 腕 3 指尖；腿：0 髖 1 膝 2 踝 3 腳尖）

    f32 yAt(f32 s) const;                                   // 軀幹鏈座標 → 高度
    f32 limbR(int chain, f32 s, f32 win = 0.14f) const;     // 四肢在 s 附近的平均半徑（到骨頭軸的距離）
    struct Trunk { f32 y, rx, z0, z1; };                    // 高度、半寬、最前面與最後面的 z
    Trunk trunk(f32 s, f32 win = 0.1f) const;
    void footBox(int side, Vec3& lo, Vec3& hi) const;       // 腳掌（腳踝以下）的範圍
};

const char* formNames();
// form：規格裡的 "form"（字串或物件，欄位見 docs/character.md）。lod：0 最細、1 中距離、2 遠
bool buildForm(const Json& form, const BodyMeasure& bm, int lod, Mesh& out, std::string* err = nullptr);
// 這種人形的手是不是由人物生成器的拳頭來做（機關人：是，換成零件的材質；骷髏：自己長指骨）
bool formUsesFist(const Json& form);
struct PMat;
PMat formFistMat(const Json& form);                          // 拳頭的材質

}  // namespace mo
