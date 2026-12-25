// mooso serve：一支程式就是整個後端，放到任何 Linux 伺服器上就能跑（不需要顯示卡）。
//
//   靜態檔      <root>/public/ 底下的檔案（匯出的網頁：index.html、mooso.js、mooso.wasm、game.json）
//   世界服務    GET /world/header              世界的表頭（道具表、分區環境；不含地形參數）
//               GET /world/node/<層>/<x>/<z>   照配方當場算出那一塊、壓縮後送出。配方只留在伺服器。
//   排行榜      GET /api/scores、POST /api/score {"name","kills","time","won"}
//   多人房間    WebSocket /play：規則在伺服器跑，每一步把各自看得到的快照送給每個人；瀏覽器只送輸入。
//   狀態        GET /healthz、GET /api/info
//
// <root> 的內容由 `mooso export server` 產生：
//   game.json       完整的遊戲包（含世界配方）
//   public/…        給瀏覽器的檔案（其中的 game.json 不含配方）
//   data/           伺服器自己寫的資料（排行榜）
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "../app/game.h"
#include "../net/http.h"

namespace mo {

struct ServerOptions {
    std::string root;
    std::string host = "0.0.0.0";
    int port = 8080;
    bool multiplayer = true;
    int maxPlayers = 8;
    f32 viewRadius = 140;          // 每位玩家只收得到這個距離內的角色
    bool quiet = false;
};

// 沒有畫面的世界：只負責「算節點」與「碰撞」。伺服器、烘焙、測試共用。
struct HeadlessWorld {
    WorldRecipe recipe;
    Solids solids;
    bool load(const Json& worldJson, std::string* err);
    const PropInfo* propInfo(int i);
    void ensureSolids(f64 x, f64 z, int ring = 1);      // 把 (x,z) 周圍的第 0 層節點放進碰撞世界
    void trim(size_t keep = 256);                        // 太多的時候丟掉最久沒用到的
    const std::vector<u8>& nodeBytes(int level, i32 nx, i32 nz);   // 壓好的節點（有快取）
    bool inRange(int level, i32 nx, i32 nz) const;
    // ---- 內部 ----
    std::vector<PropInfo> infos_; std::vector<char> have_;
    std::unordered_map<u64, u32> used_; u32 clock_ = 0;
    std::unordered_map<u64, std::vector<u8>> cache_; std::vector<u64> cacheOrder_;
    size_t cacheMax = 4096;
};

struct GameServer {
    ServerOptions opt;
    NetServer net;
    Json pack;
    GameDef def;
    HeadlessWorld world;
    Sim sim;
    bool stop = false;
    struct Stats { u64 nodes = 0, nodeBytes = 0, http = 0, ticks = 0, snapBytes = 0; f64 tickMs = 0, worstTickMs = 0, started = 0; } stats;

    bool init(const ServerOptions& o, std::string* err);
    void run();                      // 一直跑到 stop 變成 true
    void pump(f64 seconds);          // 跑一小段時間（測試用）

    // ---- 內部 ----
    struct Player { int conn = 0, k = -1; Input in; std::string name; };
    std::vector<Player> players_;
    bool roomOn_ = false;
    f64 nextTick_ = 0, endAt_ = 0;
    u32 round_ = 0;
    Json scores_;
    std::unordered_map<std::string, f64> lastPost_;
    void onHttp(const HttpRequest& rq, HttpResponse& rs);
    void serveFile(const HttpRequest& rq, HttpResponse& rs);
    void join(int conn);
    void leave(int conn);
    void resetRoom();
    void tick();
    void broadcastText(const std::string& s);
    void addScore(const std::string& name, int kills, f32 time, bool won);
    void saveScores();
    void log(const char* fmt, ...);
};

}  // namespace mo
