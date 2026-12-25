// 人形骨架：24 根身體骨頭（和 Kimodo 的 SOMA 骨架對得起來）＋3 根掛東西的骨頭＋12 根附屬骨頭（目前用在下襬：長袍、裙子、裙甲）。
// 綁定姿勢是 A 字站姿（手臂斜向下 50°），面向 -Z，右手在 +X，腳踩在 y=0。
// 綁定姿勢下每根身體骨頭的旋轉都是單位旋轉，所以「骨頭的世界旋轉」就是「從綁定姿勢轉了多少」；
// 腿、腳掌、鎖骨的綁定方向和 SOMA 相同，手臂差一個固定的角度，所以 Kimodo 的動作只要照世界旋轉搬過來就能用（見 anim/kimodo）。
// 關節位置與體態來自六副樣板身體（成年、兒童、老年各分男女，同一套拓撲）的混合，再照身材參數縮放。
#pragma once
#include "../core/math.h"

namespace mo {

enum Bone : u8 {
    B_HIPS, B_SPINE, B_SPINE2, B_CHEST, B_NECK, B_HEAD,
    B_CLAV_L, B_UARM_L, B_FARM_L, B_TWIST_L, B_HAND_L,
    B_CLAV_R, B_UARM_R, B_FARM_R, B_TWIST_R, B_HAND_R,
    B_THIGH_L, B_SHIN_L, B_FOOT_L, B_TOE_L,
    B_THIGH_R, B_SHIN_R, B_FOOT_R, B_TOE_R,
    B_PROP_R, B_PROP_L, B_BACK,
    B_AUX0, B_AUX1, B_AUX2, B_AUX3, B_AUX4, B_AUX5, B_AUX6, B_AUX7, B_AUX8, B_AUX9, B_AUX10, B_AUX11,
    B_COUNT,
    B_BODY = B_PROP_R,       // 前 24 根是身體；動作資料只管這些
    B_AUX_N = B_COUNT - B_AUX0
};
extern const i8 BONE_PARENT[B_COUNT];        // 附屬骨頭的父骨頭每個角色不同，以 Skeleton::parent 為準
extern const char* const BONE_NAME[B_COUNT];
int boneByName(const char* name);   // 找不到回 -1

struct BodyShape {
    f32 height = 1.75f;
    f32 build = 0.5f;       // 0 瘦 … 1 壯
    f32 shoulders = 1.0f;   // 肩寬倍率
    f32 hips = 1.0f;        // 臀寬倍率
    f32 legs = 1.0f;        // 腿長倍率
    f32 arms = 1.0f;        // 手臂長倍率
    f32 head = 1.0f;        // 頭大小倍率
    f32 female = 0.0f;      // 0 男性比例 … 1 女性比例
    f32 belly = 0.0f;       // 肚子
    f32 child = 0.0f;       // 0 成人 … 1 兒童的比例（頭大、四肢短）
    f32 elder = 0.0f;       // 0 … 1 老年的體態（駝背、肩膀前收）
    f32 limbs = 1.0f;       // 四肢粗細再乘上這個倍率（怪物、機器人可以用很細或很粗的手腳）
    f32 hands = 1.0f;       // 手腳掌大小倍率
};

// 樣板身體照身材參數變形的方式：每根骨頭一個 3×3 縮放（沿骨頭方向縮長度、垂直方向縮粗細），頂點照蒙皮權重混合
struct BodyWarp {
    f32 typeW[6];           // 六副樣板各取多少
    Vec3 j0[B_BODY];        // 混合後的樣板關節位置
    Vec3 j1[B_BODY];        // 變形後的關節位置（還沒乘 scale）
    f32 M[B_BODY][9];       // 每根骨頭的縮放（列優先）
    f32 scale = 1;          // 最後整個人等比縮放到指定的身高
    Vec3 apply(int bone, Vec3 p) const {
        Vec3 d = p - j0[bone];
        const f32* m = M[bone];
        return (j1[bone] + Vec3(m[0] * d.x + m[1] * d.y + m[2] * d.z, m[3] * d.x + m[4] * d.y + m[5] * d.z, m[6] * d.x + m[7] * d.y + m[8] * d.z)) * scale;
    }
};
void bodyWarp(const BodyShape& s, BodyWarp& w);
// 樣板的控制網格（428 個頂點、426 個四邊形）。pos：照 typeW 混合後的位置；skin：每個頂點 {骨頭×3, 權重×3}
int kitVerts();
int kitQuads();
const u16* kitQuad(int q);
const u8* kitSkin(int v);
Vec3 kitPos(const BodyWarp& w, int v);     // 還沒變形
Vec3 kitWarped(const BodyWarp& w, int v);  // 變形後（模型空間）

struct Skeleton {
    Vec3 rest[B_COUNT];         // 綁定姿勢下各關節的位置（模型空間）
    Quat restRot[B_COUNT];      // 綁定姿勢下的旋轉（只有手上的道具骨頭不是單位旋轉）
    i8 parent[B_COUNT];
    Vec3 armDir[2];             // 綁定姿勢的手臂方向（0 左、1 右）
    Vec3 armHinge[2];           // 手肘的轉軸
    Vec3 legDir[2][2];          // 綁定姿勢的大腿、小腿方向
    f32 upperArm = 0.29f, foreArm = 0.26f, thigh = 0.43f, shin = 0.42f, ankle = 0.08f, footLen = 0.24f;
    f32 height = 1.75f, hipHeight = 0.98f, stanceHalf = 0.1f;
    f32 headH = 0.26f;          // 下巴到頭頂
    f32 scale = 1;              // 相對 1.78 公尺標準身體的大小（手掌、配件的尺寸用）
    Vec3 grip[2];               // 手握住東西的位置（道具骨頭的原點）
    Vec3 headTop, eye, chin;
    BodyWarp warp;
    void build(const BodyShape& s);
    Xf restXf(int b) const { return Xf(rest[b], restRot[b]); }
    // 把一根附屬骨頭接到 par 底下，綁定位置 at。回傳骨頭編號；用完了回 -1
    int addAux(int par, Vec3 at);
    int auxUsed = 0;
    // 下襬骨頭（長袍、裙子、裙甲用，占掉十二根附屬骨頭）：左、右、正中間三條，各分前片、後片，每片上下兩節——
    // 上節的轉軸在髖關節、下節在膝蓋。它們不存在動作資料裡，每一格由腿的姿勢推出來（poseSkirt）：
    // 前片被往前的腿推著走、後片被往後的腿推著走，沒被推到的就垂著；正中間那一條跟著兩條腿裡比較前面（後片：後面）的那一條。
    // 所以腿不會從布料裡穿出來，布也不會黏在腿上。
    bool skirtRig = false;
    void addSkirtRig();
    static int skirtBone(int side, int back, int lower) { return B_AUX0 + side * 4 + back * 2 + lower; }     // side：0 左 1 右 2 中間
    // 披風（下半截跟著 B_BACK 轉）：capePt 是披風內側在綁定姿勢貼著的幾個地方（模型空間），各自跟著 capeBone 那根骨頭動。
    // 動作只給「被風掀起幾度」；實際的角度每一格由 poseCape 算：從鉛直線算起，而且至少掀到不穿進這幾個點
    int capeN = 0;
    Vec3 capePt[4];
    u8 capeBone[4] = {0, 0, 0, 0};
};

// 一個姿勢：髖部的位置，加上每根骨頭的「模型空間旋轉」（從綁定姿勢轉了多少）
struct Pose {
    Vec3 hips;
    Quat rot[B_COUNT];
};
void poseRest(const Skeleton& sk, Pose& p);
// 算出每根骨頭在模型空間的位置（關節位置）
void poseJoints(const Skeleton& sk, const Pose& p, Vec3* joints);
// 蒙皮矩陣：綁定姿勢的頂點 → 擺好姿勢的頂點（有下襬骨頭的話會先照腿的姿勢算好）
void poseSkin(const Skeleton& sk, const Pose& p, M34* out);
// 下襬骨頭：照腿現在的姿勢設好十二根骨頭的旋轉（沒有下襬骨頭的骨架什麼都不做）。poseSkin 會自己呼叫
void poseSkirt(const Skeleton& sk, Pose& p);
// 披風：p.rot[B_BACK] 進來時是「胸口 × 被風掀起的角度」，出去時是實際的角度（沒有披風的骨架什麼都不做）。
// 要在 poseSkirt 之後呼叫（往後擺的下襬會把披風頂起來）。poseSkin 會自己呼叫
void poseCape(const Skeleton& sk, Pose& p);
// 骨頭的模型空間變換（掛道具用）
Xf poseBone(const Skeleton& sk, const Pose& p, int bone);
void poseLerp(const Pose& a, const Pose& b, f32 t, Pose& out);
void poseBlendMask(const Pose& a, const Pose& b, const f32* weight, Pose& out);   // weight[B_COUNT]：每根骨頭取 b 的比例
// 前臂扭轉骨：取手掌相對前臂、繞前臂軸的一半扭轉。解完姿勢、或改過手掌旋轉之後呼叫
void poseTwist(const Skeleton& sk, Pose& p);
// 兩段骨的 IK（手臂 side：0 左、1 右）：把手腕放到 wrist，手肘留在 pole 那一側；回傳搆不到的距離。不改手掌的旋轉
f32 poseArmIk(const Skeleton& sk, Pose& p, int side, Vec3 wrist, Vec3 pole);
// 腿的 IK：把腳踝放到 ankle，膝蓋朝 pole；不改腳掌的旋轉
void poseLegIk(const Skeleton& sk, Pose& p, int side, Vec3 ankle, Vec3 pole);
// 兩段骨的 IK，只做最小的修正：把末端（手腕、腳踝）移到 target，上段、下段各從原本的方向轉到新的方向，
// 骨頭繞自己軸的扭轉照舊、關節留在原本彎的那一側（bias：再往這個方向偏一點）。已經在 target 上就完全不動。
// 用在已經有好姿勢、只想微調末端位置的時候（鍛造的動作貼地、握回武器）。回傳搆不到的距離。
f32 poseLimbIk(const Skeleton& sk, Pose& p, int upper, int lower, int end, Vec3 target, Vec3 bias = Vec3(0));

}  // namespace mo
