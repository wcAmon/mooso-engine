// 動作鍛造：把 Kimodo（NVIDIA 的文字→動作擴散模型，SOMA 30 關節骨架）接到引擎的動作系統上。
//
// 分工：
//   程序化動作（Clip::frames，RigPose）是「編排」——什麼時候出手、武器走哪條路、人往哪裡移動、哪一格打得到。
//     這些是玩法的一部分，由遊戲包的 JSON 決定，鍛造不會改它。
//   Kimodo 補的是「人」——重心怎麼移、腳怎麼踩、腰怎麼轉、肩膀與頭怎麼跟、空著的手怎麼擺。
//
// 做法（和「銀槍無雙」原本的離線流程相同，只是約束改成從程序化動作自動產生）：
//   1. forgePlan：在生成用的時間軸上取樣程序化動作，換成 SOMA 骨架的姿勢，寫成 Kimodo 的約束：
//        頭尾各一格全身姿勢（從哪個架式出發、收在哪個架式）；
//        中間每隔幾格約束骨盆的位置與朝向、握著東西的手（手腕位置、手掌方向）。
//      太快的招式先放慢生成（Kimodo 學的是真人的速度），之後再壓回原本的長度。
//   2. 工作程式 mooso-kimodo（tools/kimodo，另外建置）照約束取樣，一段動作試幾個種子。
//   3. forgeFinish：重定向回引擎骨架 → 貼地、踩住的腳鎖在原地 → 抬頭看前方 → 握著東西的手用 IK 貼回編排的位置
//      （武器的路線和程序化那一份完全一樣，所以打擊判定、光帶、手感都不變）→ 循環動作把頭尾接起來 → 評分。
//   結果是一條 PoseKey 軌（Clip::baked），存在遊戲包旁邊的 forge.json，執行期只是查表與混合，不需要 Kimodo。
//
// 這個檔案是純 C++、沒有相依；只有「跑模型」那一步在外部的工作程式裡。
#pragma once
#include <string>
#include <vector>

#include "motion.h"

namespace mo {

enum { SOMA_J = 30, SOMA_D = 369 };
extern const char* const SOMA_NAME[SOMA_J];
extern const i8 SOMA_PARENT[SOMA_J];
extern const f32 SOMA_OFFSET[SOMA_J][3];       // 相對父關節的位置（公尺，Y 朝上，面向 +Z，左手邊是 +X；綁定姿勢是 T 字站姿、旋轉都是單位旋轉）

// SOMA 骨架的一個姿勢（世界座標）
struct SomaPose {
    Vec3 p[SOMA_J];
    Quat q[SOMA_J];
};

// 引擎骨架 ↔ SOMA 骨架的對應（每個人物算一次）
struct SomaMap {
    f32 k = 1;                 // 引擎的腿長 ÷ SOMA 的腿長：位移照這個比例換算，步伐才會和腿一樣長
    Quat armQ[2];              // 引擎的 A 字手臂 → SOMA 的 T 字手臂
    Vec3 midE, midRestE;       // 兩個髖關節的中點：相對髖骨、綁定姿勢下的位置（引擎）
    Vec3 midS, midRestS;       // 同上（SOMA）
    void init(const Skeleton& sk);
};

// 角色的根（實體的位置與面向）：公尺、弧度；yaw 正值＝往右轉
struct ForgeRoot {
    f32 fwd = 0, side = 0, up = 0, yaw = 0;
};

// 引擎的姿勢（模型空間）＋根 → SOMA 的姿勢（世界座標）
void somaFromPose(const SomaMap& m, const Skeleton& sk, const Pose& pose, const ForgeRoot& root, SomaPose& out);
// Kimodo 的輸出（骨盆位置＋30 個相對旋轉 xyzw）→ SOMA 的世界姿勢
void somaFk(const f32* root3, const f32* local30x4, SomaPose& out);
// SOMA 的世界姿勢 → 引擎的姿勢（世界空間：hips 是世界位置、rot 是世界旋轉）
void somaToWorld(const SomaMap& m, const Skeleton& sk, const SomaPose& sp, Pose& world);

struct ForgeOpts {
    std::string prompt;            // 完整的英文描述；空的就用 forgePrompt 自動寫的
    int seeds = 4;                 // 試幾個種子，留分數最好的
    int steps = 50;                // 擴散步數
    f32 textCfg = 2, conCfg = 2;   // 文字、約束的引導強度
    f32 pull = 0;                  // 每一步把預測往約束拉多少（0＝只靠引導）
    f32 rootPull = -1;             // 根的路線另外用這個強度；-1＝自動（自然循環 1，其他和 pull 相同）
    int release = 0;               // 最後幾步放手
    // 循環動作的做法。natural：只給等速的根路線，讓模型自己走／跑，再從整段裡截出最像一圈的那一段（接縫交叉淡化、
    // 對齊左腳落地、壓成編排的長度）；keyed：每一圈的邊界釘住程序化的姿勢。auto：會移動的循環用 natural，原地的用 keyed。
    std::string loop = "auto";
    f32 stretch = 0;               // 放慢幾倍生成；0＝自動（短的招式放慢到大約 1.4 秒，最多 2 倍）
    // 一閃而過的位移（0.2 秒衝七公尺）真人做不到，模型也生不出來，硬要它跟只會整個人落在後面好幾公尺。
    // 所以給模型的根路線，水平速度超過 maxSpeed（公尺／秒，以生成的時間算）的部分就不叫它跑：
    // 身體做的是「蹬出去一大步」，遊戲裡角色照樣瞬間移動那麼遠（那幾格腳會滑，本來就是殘影）。0＝不限。循環動作不受影響
    f32 maxSpeed = 6.0f;
    int keyEvery = 0;              // 每幾格約束一次骨盆與手；0＝自動
    int pre = -1, post = -1;       // 前後多生成幾格（讓模型有「從架式開始、回到架式」的前後文）；-1＝自動
    int cycles = 0;                // 循環動作一次生成幾圈（取中間那一圈）；0＝自動
    std::string arms = "auto";     // auto：握著東西的手照編排、空手用 Kimodo 的；all：兩隻手都照編排；free：兩隻手都用 Kimodo 的
    bool feet = true;              // 貼地、鎖腳
    bool look = true;              // 抬頭看前方
    f32 lookPull = 0.75f, pitchLo = -9, pitchHi = 14;
    void read(const Json& j);      // 讀規格裡的 "kimodo": {...}
};

struct ForgeJob {
    // ── 呼叫的人填
    const Clip* clip = nullptr;
    const Skeleton* sk = nullptr;
    ForgeOpts o;
    std::vector<ForgeRoot> track;  // 遊戲裡這段動作的根運動（含遊戲另外加的衝刺、騰空）；空的＝用動作自己的
    f32 trackRate = 30;            // track 每秒幾個樣本
    // ── forgePlan 算出來的
    SomaMap map;
    int T = 0;                     // 要生成幾格（30 fps）
    int pre = 0, N = 0;            // 動作本身從第 pre 格開始、共 N 格（最後一格是動作的結尾）
    int cycles = 1, take0 = 0;     // 取用的那一段從第幾格開始
    bool natural = false;          // 自然循環（見 ForgeOpts::loop）
    bool moving = false;           // 循環動作：一圈下來根有沒有移動
    f32 rootPull = 0;              // 實際用的根強度
    f32 stretch = 1;
    f32 heading0 = 0;              // 第一格的朝向（弧度，SOMA 的慣例）
    f32 topSpeed = 0, trimmed = 0; // 根路線最快多少（公尺／秒，生成的時間）；限速之後少跑了幾公尺（0＝沒有被限速）
    std::vector<ForgeRoot> root;   // 每一格的根
    std::vector<RigPose> rig;      // 每一格的程序化姿勢
    std::vector<Pose> proc;        // 同上，解成骨頭姿勢（模型空間）
    std::vector<SomaPose> soma;    // 同上，換成 SOMA（世界座標）
    std::vector<u8> con;           // 每一格下了哪些約束：1 骨盆、2 左手、4 右手、8 全身
    std::vector<u8> hold;          // 每一格哪隻手照編排：1 左、2 右
    std::vector<f32> obs, mask;    // [T, 369]：給工作程式的觀測值與遮罩
    f32 timeOf(int g) const;       // 第 g 格對應動作的第幾秒
};

struct ForgeTake {
    std::vector<PoseKey> keys;     // 和 clip.frames 一格對一格
    int seed = 0;
    // 分數（越小越好）：key 關鍵格的手離目標多遠（公尺）、all 整段平均、slip 腳貼地時滑了多少（公分／格）、
    // jerk 抖動、root 骨盆偏離多少、miss 手貼回武器時搆不到的最大距離、fit 為了搆得到而把武器挪了多遠
    // lag 修正後身體離編排的位置最多還差多少（公尺）
    f32 key = 0, all = 0, slip = 0, jerk = 0, rootErr = 0, miss = 0, fit = 0, lag = 0, total = 0;
    // 自然循環：截出來的那一圈原本幾格（0＝不是自然循環）、接縫前後差多少（公尺，位置加速度的均方根）、兩腳前後擺幅（公尺）
    int period = 0;
    f32 loopErr = 0, stride = 0;
    std::string note;              // forgeFinish 回 false 時：為什麼這一次不能用
};

// 這段動作要給 Kimodo 的英文描述：規格有寫 kimodo.prompt 就用它，否則用自動寫的（揮擊方向、步法…）加上武器的說法。
// 回空字串＝沒有描述可用（keys 動作的名字認不出來，又沒寫 prompt）：這段不鍛造。
std::string forgePrompt(const Clip& clip, const std::string& style);
bool forgePlan(ForgeJob& job, std::string* err = nullptr);
// rootPos [T,3]、localRot [T,30,4]：工作程式輸出的 root_positions.f32、local_rotations_xyzw.f32
bool forgeFinish(const ForgeJob& job, const f32* rootPos, const f32* localRot, int frames, ForgeTake& out);

}  // namespace mo
