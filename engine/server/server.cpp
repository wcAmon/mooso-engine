#include "server.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>

namespace mo {
namespace {
f64 nowSec() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (f64)ts.tv_sec + ts.tv_nsec * 1e-9; }
u64 nodeKey(int level, i32 nx, i32 nz) { return (u64)level << 60 | (u64)((u32)(nx + (1 << 29)) & 0x3fffffff) << 30 | (u64)((u32)(nz + (1 << 29)) & 0x3fffffff); }
// 網址裡的路徑：不准往上跳、不准隱藏檔
bool safePath(const std::string& p) {
    if (p.empty() || p[0] != '/' || p.find("..") != std::string::npos || p.find('\\') != std::string::npos || p.find("/.") != std::string::npos || p.find('\0') != std::string::npos) return false;
    for (unsigned char c : p) if (c < 0x20) return false;
    return true;
}
std::string cleanName(const std::string& s) {
    std::string o; int cp = 0;
    for (size_t i = 0; i < s.size() && cp < 16 && o.size() < 48;) {
        unsigned char c = (unsigned char)s[i];
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) break;
        bool ok = true;
        for (size_t k = 1; k < n; k++) if (((unsigned char)s[i + k] & 0xC0) != 0x80) ok = false;
        if (!ok) break;
        if (c >= 0x20 && c != '<' && c != '>' && c != '&' && c != '"' && c != '\'' && c != 0x7f) { o.append(s, i, n); cp++; }
        i += n;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o.empty() ? "無名" : o;
}
}  // namespace

// ---------------------------------------------------------------- 沒有畫面的世界
bool HeadlessWorld::load(const Json& j, std::string* err) {
    if (!recipe.load(j, err)) return false;
    solids.clear(); solids.chunk = recipe.chunk;
    infos_.assign(recipe.props.size(), PropInfo()); have_.assign(recipe.props.size(), 0);
    used_.clear(); cache_.clear(); cacheOrder_.clear();
    return true;
}
const PropInfo* HeadlessWorld::propInfo(int i) {
    if (i < 0 || i >= (int)recipe.props.size()) return nullptr;
    if ((int)infos_.size() < (int)recipe.props.size()) { infos_.resize(recipe.props.size()); have_.resize(recipe.props.size(), 0); }
    if (!have_[i]) { Mesh tmp; buildProp(recipe.props[i], tmp, &infos_[i]); have_[i] = 1; }
    return &infos_[i];
}
bool HeadlessWorld::inRange(int level, i32 nx, i32 nz) const {
    if (level < 0 || level >= recipe.levels) return false;
    f64 size = recipe.nodeSize(level);
    i32 lim = (i32)mceil((f32)(recipe.extent / size)) + 1;
    return nx >= -lim && nx < lim && nz >= -lim && nz < lim;
}
void HeadlessWorld::ensureSolids(f64 x, f64 z, int ring) {
    clock_++;
    i32 cx = (i32)mfloor((f32)(x / recipe.chunk)), cz = (i32)mfloor((f32)(z / recipe.chunk));
    for (i32 dz = -ring; dz <= ring; dz++) for (i32 dx = -ring; dx <= ring; dx++) {
        i32 nx = cx + dx, nz = cz + dz;
        u64 k = Solids::key(nx, nz);
        auto it = used_.find(k);
        if (it != used_.end()) { it->second = clock_; continue; }
        NodeData n;
        recipe.generate(0, nx, nz, n);
        solids.add(n, [this](int i) { return propInfo(i); });
        used_[k] = clock_;
    }
}
void HeadlessWorld::trim(size_t keep) {
    if (used_.size() <= keep) return;
    std::vector<std::pair<u32, u64>> v;
    for (auto& kv : used_) v.push_back({kv.second, kv.first});
    std::sort(v.begin(), v.end());
    for (size_t i = 0; i + keep < v.size(); i++) { u64 k = v[i].second; solids.remove((i32)(u32)(k >> 32), (i32)(u32)k); used_.erase(k); }
}
const std::vector<u8>& HeadlessWorld::nodeBytes(int level, i32 nx, i32 nz) {
    u64 k = nodeKey(level, nx, nz);
    auto it = cache_.find(k);
    if (it != cache_.end()) return it->second;
    if (cache_.size() >= cacheMax) {          // 丟掉最早放進來的一半
        size_t half = cacheOrder_.size() / 2;
        for (size_t i = 0; i < half; i++) cache_.erase(cacheOrder_[i]);
        cacheOrder_.erase(cacheOrder_.begin(), cacheOrder_.begin() + (long)half);
    }
    NodeData n;
    recipe.generate(level, nx, nz, n);
    std::vector<u8>& out = cache_[k];
    encodeNode(n, out);
    cacheOrder_.push_back(k);
    return out;
}

// ---------------------------------------------------------------- 伺服器
void GameServer::log(const char* fmt, ...) {
    if (opt.quiet) return;
    char t[32]; time_t now = time(nullptr); tm g; localtime_r(&now, &g); strftime(t, sizeof t, "%H:%M:%S", &g);
    printf("[%s] ", t);
    va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    printf("\n"); fflush(stdout);
}
bool GameServer::init(const ServerOptions& o, std::string* err) {
    opt = o;
    while (opt.root.size() > 1 && opt.root.back() == '/') opt.root.pop_back();
    std::string text, e;
    if (!readFile(opt.root + "/game.json", text)) { if (err) *err = "讀不到 " + opt.root + "/game.json（<root> 要是 mooso export server 產生的資料夾）"; return false; }
    pack = Json::parse(text, &e);
    if (!e.empty()) { if (err) *err = "game.json 不是合法的 JSON：" + e; return false; }
    if (pack["world"].has("stream")) { if (err) *err = "伺服器端的 game.json 要含完整的世界配方（world），不是 stream 表頭"; return false; }
    if (!world.load(pack["world"], err)) return false;
    if (!def.build(pack, &world.recipe, err, false)) return false;
    def.sim.navRows = 24;          // 尋路格子分幾步算完，單一步不會卡太久
    if (readFile(opt.root + "/data/scores.json", text)) { scores_ = Json::parse(text, &e); if (!e.empty() || !scores_.isArr()) scores_ = Json::arr(); } else scores_ = Json::arr();
    net.onHttp = [this](const HttpRequest& rq, HttpResponse& rs) { onHttp(rq, rs); };
    net.onWsAccept = [this](const HttpRequest& rq) { return opt.multiplayer && rq.path == "/play"; };
    net.onWsOpen = [this](int conn, const HttpRequest&) { join(conn); };
    net.onWsClose = [this](int conn) { leave(conn); };
    net.onWsMessage = [this](int conn, const u8* d, size_t n, bool text) {
        for (auto& p : players_) if (p.conn == conn) {
            if (text) { if (n < 200) { std::string er; Json j = Json::parse(std::string((const char*)d, n), &er); if (er.empty() && j.has("name")) p.name = cleanName(j.str("name", "")); } return; }
            Input in;
            if (!decodeInput(d, n, in)) return;
            u16 pressed = p.in.pressed;          // 還沒被用掉的「剛按下」要留著
            p.in = in; p.in.pressed |= pressed;
            return;
        }
    };
    if (!net.listen(opt.host, opt.port, err)) return false;
    stats.started = nowSec();
    return true;
}
void GameServer::broadcastText(const std::string& s) { for (auto& p : players_) net.wsSend(p.conn, s.data(), s.size(), true); }
void GameServer::resetRoom() {
    round_++;
    sim.init(&def.sim, &world.solids, (u32)pack.i("seed", 12345) + round_ * 7919u);
    sim.ground = [this](f64 x, f64 z) { return world.recipe.height(x, z); };
    world.ensureSolids(def.spawnX, def.spawnZ, 1);
    for (size_t i = 0; i < players_.size(); i++) {
        f32 a = (f32)i * 2.4f;
        players_[i].k = sim.addPlayer(def.playerArch, def.spawnX + mcos(a) * 1.6f * (i ? 1 : 0), def.spawnZ + msin(a) * 1.6f * (i ? 1 : 0), def.spawnYaw);
        players_[i].in = Input();
    }
    roomOn_ = true; endAt_ = 0; nextTick_ = nowSec();
}
void GameServer::join(int conn) {
    if ((int)players_.size() >= opt.maxPlayers) {
        std::string s = "{\"type\":\"full\"}"; net.wsSend(conn, s.data(), s.size(), true); net.closeConn(conn); return;
    }
    Player p; p.conn = conn; p.name = "玩家" + std::to_string(conn);
    players_.push_back(p);
    if (players_.size() == 1 || !roomOn_) resetRoom();
    else {
        size_t i = players_.size() - 1; f32 a = (f32)i * 2.4f;
        players_[i].k = sim.addPlayer(def.playerArch, def.spawnX + mcos(a) * 1.6f, def.spawnZ + msin(a) * 1.6f, def.spawnYaw);
    }
    Json h = Json::obj();
    h.set("type", "hello"); h.set("tickRate", def.sim.tickRate); h.set("players", (int)players_.size()); h.set("round", (int)round_);
    std::string s = h.dump(); net.wsSend(conn, s.data(), s.size(), true);
    log("加入：連線 %d，現在 %zu 人", conn, players_.size());
    broadcastText("{\"type\":\"players\",\"n\":" + std::to_string(players_.size()) + "}");
}
void GameServer::leave(int conn) {
    for (size_t i = 0; i < players_.size(); i++) if (players_[i].conn == conn) {
        if (roomOn_) sim.removePlayer(players_[i].k);
        players_.erase(players_.begin() + (long)i);
        log("離開：連線 %d，現在 %zu 人", conn, players_.size());
        broadcastText("{\"type\":\"players\",\"n\":" + std::to_string(players_.size()) + "}");
        break;
    }
    if (players_.empty()) roomOn_ = false;          // 沒人了：下一個人進來時重新開始
}
void GameServer::tick() {
    f64 t0 = nowSec();
    // 每位玩家周圍的碰撞世界
    std::vector<Input> ins(sim.players.size());
    for (auto& p : players_) {
        if (p.k < 0 || p.k >= (int)sim.players.size() || sim.players[p.k] < 0) continue;
        const Ent& e = sim.ents[sim.players[p.k]];
        world.ensureSolids(e.x, e.z, 1);
        ins[p.k] = p.in;
        p.in.pressed = 0;
    }
    if (stats.ticks % 300 == 0) world.trim();
    sim.step(ins.data(), (int)ins.size());
    Snapshot snap; std::vector<u8> bytes;
    for (auto& p : players_) {
        if (p.k < 0 || p.k >= (int)sim.players.size() || sim.players[p.k] < 0) continue;
        const Ent& e = sim.ents[sim.players[p.k]];
        takeSnapshot(sim, p.k, snap, e.x, e.z, opt.viewRadius);
        // 自己排第一個（位置以第一個角色為基準）；太遠的事件不送
        for (size_t i = 0; i < snap.ents.size(); i++) if (snap.ents[i].id == e.id) { std::swap(snap.ents[0], snap.ents[i]); break; }
        f32 r2 = (opt.viewRadius + 20) * (opt.viewRadius + 20);
        snap.events.erase(std::remove_if(snap.events.begin(), snap.events.end(), [&](const SimEvent& ev) {
            if (ev.type == EV_WAVE || ev.type == EV_WIN || ev.type == EV_LOSE) return false;
            f32 dx = ev.x - (f32)(e.x - sim.originX), dz = ev.z - (f32)(e.z - sim.originZ);
            return dx * dx + dz * dz > r2;
        }), snap.events.end());
        encodeSnapshot(snap, bytes);
        net.wsSend(p.conn, bytes.data(), bytes.size(), false);
        stats.snapBytes += bytes.size();
    }
    stats.ticks++;
    // 結束：記分，過幾秒開新的一場
    if ((sim.won || sim.lost) && endAt_ == 0) {
        endAt_ = nowSec() + 8;
        for (auto& p : players_) addScore(p.name, sim.kills, sim.time, sim.won);
        saveScores();
        log("這一場結束：%s，擊破 %d，%.0f 秒", sim.won ? "勝利" : "失敗", sim.kills, sim.time);
        broadcastText(std::string("{\"type\":\"end\",\"won\":") + (sim.won ? "true" : "false") + ",\"kills\":" + std::to_string(sim.kills) + ",\"next\":8}");
    }
    if (endAt_ > 0 && nowSec() >= endAt_) { resetRoom(); broadcastText("{\"type\":\"restart\"}"); }
    f64 ms = (nowSec() - t0) * 1000;
    stats.tickMs += ms; stats.worstTickMs = mmax(stats.worstTickMs, ms);
}
void GameServer::addScore(const std::string& name, int kills, f32 time, bool won) {
    Json s = Json::obj();
    s.set("name", cleanName(name)); s.set("kills", mclamp(kills, 0, 1000000)); s.set("time", (f64)(i32)mclamp(time, 0.0f, 86400.0f)); s.set("won", won); s.set("at", (f64)::time(nullptr));
    scores_.push(s);
    std::stable_sort(scores_.a.begin(), scores_.a.end(), [](const Json& a, const Json& b) {
        if (a.boolean("won", false) != b.boolean("won", false)) return a.boolean("won", false);
        if (a.i("kills", 0) != b.i("kills", 0)) return a.i("kills", 0) > b.i("kills", 0);
        return a.f("time", 0) < b.f("time", 0);
    });
    if (scores_.a.size() > 50) scores_.a.resize(50);
}
void GameServer::saveScores() {
    mkdir((opt.root + "/data").c_str(), 0755);
    std::string tmp = opt.root + "/data/scores.json.tmp";
    if (writeFile(tmp, scores_.dump())) rename(tmp.c_str(), (opt.root + "/data/scores.json").c_str());
}
void GameServer::serveFile(const HttpRequest& rq, HttpResponse& rs) {
    std::string p = rq.path;
    if (!safePath(p)) { rs.status = 403; rs.body = "forbidden\n"; return; }
    if (p.back() == '/') p += "index.html";
    std::string full = opt.root + "/public" + p;
    struct stat st;
    if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > (64 << 20)) { rs.status = 404; rs.body = "not found\n"; return; }
    char etag[64]; snprintf(etag, sizeof etag, "\"%llx-%llx\"", (unsigned long long)st.st_size, (unsigned long long)st.st_mtime);
    rs.headers.push_back({"ETag", etag}); rs.headers.push_back({"Cache-Control", "no-cache"});
    rs.type = mimeType(full);
    if (rq.header("if-none-match") == etag) { rs.status = 304; return; }
    if (!readFile(full, rs.body)) { rs.status = 404; rs.body = "not found\n"; }
}
void GameServer::onHttp(const HttpRequest& rq, HttpResponse& rs) {
    stats.http++;
    const std::string& p = rq.path;
    if (p == "/healthz") { rs.body = "ok\n"; return; }
    if (p.compare(0, 7, "/world/") == 0 || p.compare(0, 5, "/api/") == 0) rs.headers.push_back({"Access-Control-Allow-Origin", "*"});
    if (rq.method == "OPTIONS") { rs.status = 204; rs.headers.push_back({"Access-Control-Allow-Methods", "GET, POST"}); rs.headers.push_back({"Access-Control-Allow-Headers", "Content-Type"}); return; }
    if (p == "/world/header") { rs.type = "application/json; charset=utf-8"; rs.body = world.recipe.header().dump(); return; }
    if (p.compare(0, 12, "/world/node/") == 0) {
        int level = 0, nx = 0, nz = 0; char extra = 0;
        if (rq.method != "GET" || sscanf(p.c_str() + 12, "%d/%d/%d%c", &level, &nx, &nz, &extra) != 3 || !world.inRange(level, nx, nz)) { rs.status = 404; rs.body = "no such node\n"; return; }
        const std::vector<u8>& b = world.nodeBytes(level, nx, nz);
        rs.type = "application/octet-stream"; rs.body.assign((const char*)b.data(), b.size());
        rs.headers.push_back({"Cache-Control", "public, max-age=3600"});
        stats.nodes++; stats.nodeBytes += b.size();
        return;
    }
    if (p == "/api/info") {
        Json j = Json::obj();
        j.set("title", def.title); j.set("mode", def.mode); j.set("players", (int)players_.size()); j.set("maxPlayers", opt.maxPlayers); j.set("multiplayer", opt.multiplayer);
        j.set("tickRate", def.sim.tickRate); j.set("uptime", (f64)(i64)(nowSec() - stats.started)); j.set("nodesServed", (f64)stats.nodes); j.set("nodeBytes", (f64)stats.nodeBytes);
        j.set("ticks", (f64)stats.ticks); j.set("tickMs", stats.ticks ? stats.tickMs / (f64)stats.ticks : 0.0); j.set("worstTickMs", stats.worstTickMs); j.set("snapshotBytes", (f64)stats.snapBytes);
        j.set("extent", world.recipe.extent); j.set("chunk", (f64)world.recipe.chunk); j.set("levels", world.recipe.levels);
        rs.type = "application/json; charset=utf-8"; rs.body = j.dump();
        return;
    }
    if (p == "/api/scores") {
        Json top = Json::arr();
        for (size_t i = 0; i < scores_.size() && i < 20; i++) top.push(scores_[i]);
        rs.type = "application/json; charset=utf-8"; rs.body = top.dump(); return;
    }
    if (p == "/api/score") {
        if (rq.method != "POST") { rs.status = 405; return; }
        f64 now = nowSec();
        auto it = lastPost_.find(rq.peer);
        if (it != lastPost_.end() && now - it->second < 3) { rs.status = 429; rs.body = "too many\n"; return; }
        if (lastPost_.size() > 10000) lastPost_.clear();
        lastPost_[rq.peer] = now;
        std::string e; Json j = Json::parse(rq.body, &e);
        if (!e.empty() || !j.isObj()) { rs.status = 400; rs.body = "bad json\n"; return; }
        addScore(j.str("name", ""), j.i("kills", 0), j.f("time", 0), j.boolean("won", false));
        saveScores();
        rs.type = "application/json; charset=utf-8"; rs.body = "{\"ok\":true}";
        return;
    }
    if (rq.method != "GET" && rq.method != "HEAD") { rs.status = 405; return; }
    serveFile(rq, rs);
}
void GameServer::pump(f64 seconds) {
    f64 until = nowSec() + seconds;
    const f64 dt = 1.0 / def.sim.tickRate;
    while (!stop) {
        f64 now = nowSec();
        if (now >= until) break;
        f64 wait = roomOn_ ? mmax(0.0, nextTick_ - now) : 0.25;
        net.poll((int)(mmin(mmin(wait, until - now), 0.25) * 1000));
        now = nowSec();
        int guard = 0;
        while (roomOn_ && now >= nextTick_ && guard++ < 4) { tick(); nextTick_ += dt; }
        if (roomOn_ && now - nextTick_ > 0.5) nextTick_ = now;          // 落後太多就不追了
    }
}
void GameServer::run() {
    log("mooso 伺服器：http://%s:%d/　遊戲「%s」　多人%s", opt.host == "0.0.0.0" ? "localhost" : opt.host.c_str(), net.port(), def.title.c_str(), opt.multiplayer ? "開" : "關");
    while (!stop) pump(3600);
}

}  // namespace mo
