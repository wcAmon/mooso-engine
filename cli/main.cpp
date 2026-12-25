// mooso：操作引擎的唯一入口（給 agent 用的命令列）。
//   不需要顯示卡的指令：new、check、describe、bake、export、serve、version
//   需要顯示卡的指令（在 visual.cpp）：shot、character、motion、run
// 每個指令成功回 0、失敗回 1；訊息寫在標準輸出，錯誤原因是一句看得懂的話。
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <map>
#include <thread>

#include "cli.h"
#include "../engine/server/server.h"

using namespace mo;

const char* MOOSO_VERSION = "0.1.0";

// ---------------------------------------------------------------- 小工具
Args parseArgs(int argc, char** argv, int from) {
    Args a;
    for (int i = from; i < argc; i++) {
        std::string t = argv[i];
        if (t.size() > 2 && t[0] == '-' && t[1] == '-') {
            std::string k = t.substr(2), v = "1";
            size_t eq = k.find('=');
            if (eq != std::string::npos) { v = k.substr(eq + 1); k = k.substr(0, eq); }
            else if (i + 1 < argc && !(argv[i + 1][0] == '-' && argv[i + 1][1] == '-')) v = argv[++i];
            a.opt[k] = v;
        } else a.pos.push_back(t);
    }
    return a;
}
bool isDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool isFile(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
long fileSize(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (long)st.st_size : -1; }
bool mkdirs(const std::string& p) {
    std::string cur;
    for (size_t i = 0; i <= p.size(); i++) {
        if (i == p.size() || p[i] == '/') { if (!cur.empty() && !isDir(cur) && mkdir(cur.c_str(), 0755) != 0 && !isDir(cur)) return false; }
        if (i < p.size()) cur.push_back(p[i]);
    }
    return true;
}
bool copyFile(const std::string& from, const std::string& to) { std::string d; return readFile(from, d) && writeFile(to, d); }
std::string dirOf(const std::string& p) { size_t s = p.rfind('/'); return s == std::string::npos ? "." : s == 0 ? "/" : p.substr(0, s); }
static std::string replaceAll(std::string s, const std::string& a, const std::string& b) { for (size_t at = 0; (at = s.find(a, at)) != std::string::npos; at += b.size()) s.replace(at, a.size(), b); return s; }
static std::string htmlEscape(const std::string& s) { std::string o; for (char c : s) { if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;"; else if (c == '"') o += "&quot;"; else o.push_back(c); } return o; }
// 引擎的檔案（網頁外殼、wasm、範本、文件）在哪：環境變數 MOOSO_HOME，或從執行檔往上找
std::string engineHome() {
    const char* env = getenv("MOOSO_HOME");
    if (env && isFile(std::string(env) + "/platform/web/mooso.js")) return env;
    char buf[4096]; ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    std::string dir = n > 0 ? dirOf(std::string(buf, (size_t)n)) : ".";
    for (int i = 0; i < 5; i++) { if (isFile(dir + "/platform/web/mooso.js")) return dir; if (isFile(dir + "/share/mooso/platform/web/mooso.js")) return dir + "/share/mooso"; dir = dirOf(dir); }
    return "";
}
bool loadPack(const std::string& path, Json& pack, std::string* err) {
    std::string text, e;
    std::string file = isDir(path) ? path + "/game.json" : path;
    if (!readFile(file, text)) { *err = "讀不到 " + file; return false; }
    pack = Json::parse(text, &e);
    if (!e.empty()) { *err = file + " 不是合法的 JSON：" + e; return false; }
    if (!pack.isObj()) { *err = file + " 的最外層要是一個物件"; return false; }
    // world.models 的值可以是檔名（相對於 game.json 的資料夾）：用 mooso prop 單獨做好的物件，在這裡帶進來
    for (size_t i = 0; i < pack.k.size(); i++) {
        if (pack.k[i] != "world" || !pack.a[i].isObj()) continue;
        Json& w = pack.a[i];
        for (size_t q = 0; q < w.k.size(); q++) {
            if (w.k[q] != "models" || !w.a[q].isObj()) continue;
            Json& ms = w.a[q];
            for (size_t m = 0; m < ms.a.size(); m++) {
                if (!ms.a[m].isStr()) continue;
                std::string rel = ms.a[m].str(), mt;
                if (rel.empty() || rel[0] == '/' || rel.find("..") != std::string::npos) { *err = "world.models「" + ms.k[m] + "」的檔名要是 game.json 資料夾底下的相對路徑：" + rel; return false; }
                if (!readFile(dirOf(file) + "/" + rel, mt)) { *err = "world.models「" + ms.k[m] + "」讀不到 " + dirOf(file) + "/" + rel; return false; }
                Json mj = Json::parse(mt, &e);
                if (!e.empty() || !mj.isObj()) { *err = rel + " 不是合法的物件規格：" + (e.empty() ? "最外層要是一個物件" : e); return false; }
                ms.a[m] = mj;
            }
        }
    }
    // 旁邊有 forge.json（mooso forge 鍛造出來的全身動作）就一起帶上
    std::string ft;
    if (!pack.has("forge") && readFile(dirOf(file) + "/forge.json", ft)) {
        Json fj = Json::parse(ft, &e);
        if (e.empty() && fj.isObj()) pack.set("forge", fj);
    }
    return true;
}
// 不含鍛造資料的遊戲包（給伺服器、給人看的原始檔用：那一大段 base64 只有畫面需要）
static Json withoutForge(const Json& pack) {
    Json o = Json::obj();
    for (size_t i = 0; i < pack.k.size(); i++) if (pack.k[i] != "forge") o.set(pack.k[i], pack.a[i]);
    return o;
}
static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---------------------------------------------------------------- new
static int cmdNew(const Args& a) {
    if (a.pos.empty()) { printf("用法：mooso new <資料夾> [--template action|shooter] [--title 名稱]\n"); return 1; }
    std::string home = engineHome(), tpl = a.get("template", "action"), dir = a.pos[0];
    std::string src = home + "/examples/" + tpl + "/game.json", text;
    if (home.empty() || !readFile(src, text)) { printf("找不到範本 %s（可用：action、shooter）\n", tpl.c_str()); return 1; }
    if (isFile(dir + "/game.json")) { printf("%s/game.json 已經存在，不覆蓋。\n", dir.c_str()); return 1; }
    std::string err; Json pack = Json::parse(text, &err);
    if (a.has("title")) pack.set("title", a.get("title", ""));
    pack.set("seed", (int)(time(nullptr) % 1000000));
    if (!mkdirs(dir) || !writeFile(dir + "/game.json", pack.dump(1))) { printf("寫不進 %s\n", dir.c_str()); return 1; }
    printf("建立了 %s/game.json（範本：%s）。\n接下來：\n  mooso check %s            檢查並列出內容\n  mooso run %s --bot        無頭跑一場，看統計與截圖\n  mooso describe             看遊戲包可以寫哪些欄位\n", dir.c_str(), tpl.c_str(), dir.c_str(), dir.c_str());
    return 0;
}

// ---------------------------------------------------------------- check
static int cmdCheck(const Args& a) {
    if (a.pos.empty()) { printf("用法：mooso check <game.json|資料夾> [--json]\n"); return 1; }
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    HeadlessWorld world;
    if (pack["world"].has("stream")) { printf("錯誤：這是匯出後給瀏覽器的遊戲包（world 只有 stream 表頭），請檢查原始的 game.json。\n"); return 1; }
    if (!world.load(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
    GameDef def;
    double t0 = nowMs();
    if (!def.build(pack, &world.recipe, &err, false)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    std::vector<std::string> warn;
    const WorldRecipe& r = world.recipe;
    // 出生點、敵兵出生點有沒有卡在牆裡、有沒有超出世界
    world.ensureSolids(def.spawnX, def.spawnZ, 1);
    f32 gy = 0; world.solids.height(def.spawnX, def.spawnZ, gy);
    if (world.solids.inside(def.spawnX, gy + 0.9f, def.spawnZ)) warn.push_back("玩家的出生點在牆或道具裡面");
    if (mabs((f32)def.spawnX) > r.extent || mabs((f32)def.spawnZ) > r.extent) warn.push_back("玩家的出生點在世界範圍之外");
    int total = 0;
    for (auto& s : def.sim.spawns) {
        total += s.count;
        if (mabs((f32)s.x) > r.extent || mabs((f32)s.z) > r.extent) warn.push_back("有出生點在世界範圍之外（" + def.sim.arch[s.arch].name + "）");
        world.ensureSolids(s.x, s.z, 0);
        f32 y = 0; world.solids.height(s.x, s.z, y);
        if (s.radius < 2 && world.solids.inside(s.x, y + 0.9f, s.z)) warn.push_back("出生點在牆或道具裡面（" + def.sim.arch[s.arch].name + "）");
    }
    if (def.sim.objective == "defeat" && def.sim.goal > total) warn.push_back("目標要擊破 " + std::to_string(def.sim.goal) + " 個，但所有出生點加起來只有 " + std::to_string(total) + " 個，永遠贏不了");
    if (def.sim.objective == "survive" && def.sim.timeLimit <= 0) warn.push_back("objective 是 survive 但沒有 timeLimit");
    if (!def.sim.arch[def.playerArch].hero) warn.push_back("玩家用的原型（" + def.sim.arch[def.playerArch].name + "）沒有標 hero:true，不能用玩家的操作方式");
    // 每一種道具都建一次：建不出來是錯誤；寫了卻沒被用到的欄位、面數太多的都提醒
    size_t propTris = 0, propMax = 0;
    double propMs = 0, slowMs = 0;
    std::string slow;
    for (size_t i = 0; i < r.props.size(); i++) {
        std::vector<std::string> pw;
        std::string pe;
        size_t tris = 0;
        double p0 = nowMs();
        std::string ty = r.props[i].str("type", "");
        if (!lintProp(r.props[i], pw, &pe, &tris)) { printf("錯誤（世界的道具 %zu「%s」）：%s\n", i, ty.c_str(), pe.c_str()); return 1; }
        double ms = (nowMs() - p0) * 0.5;          // lintProp 連遠距離版本一共建兩次
        propMs += ms; propTris += tris; propMax = mmax(propMax, tris);
        if (ms > slowMs) { slowMs = ms; slow = ty; }
        for (auto& w : pw) warn.push_back("道具 " + std::to_string(i) + "「" + ty + "」的 " + w);
        if (tris > 60000) warn.push_back("道具 " + std::to_string(i) + "「" + ty + "」有 " + std::to_string(tris) + " 個三角形，同時出現很多個會拖慢畫面（用 mooso prop 看哪裡可以省）");
    }
    // 鍛造的全身動作（forge.json）：規格改過的那幾段對不上，執行時會退回程序化動作
    int fgOk = 0, fgStale = 0, fgNone = 0;
    bool hasForge = pack["forge"]["sets"].isObj();
    if (hasForge) {
        std::string names;
        for (size_t mi = 0; mi < def.motions.size(); mi++) {
            const Json& fg = pack["forge"]["sets"][def.motionKeys[mi].c_str()];
            std::vector<u8> used(def.motions[mi].clips.size(), 0);
            for (size_t k = 0; k < def.arch.size(); k++) {
                if (def.arch[k].motion != (int)mi) continue;
                for (int c : def.sim.arch[k].clip) if (c >= 0) used[c] = 1;
                std::string pre = def.sim.arch[k].name + ":";
                for (auto& m : def.sim.moves) if (m.name.rfind(pre, 0) == 0 && m.clip >= 0 && m.clip < (int)used.size()) used[m.clip] = 1;
            }
            for (size_t ci = 0; ci < used.size(); ci++) {
                const Clip& c = def.motions[mi].clips[ci];
                if (!used[ci] || (c.kimodo.type == Json::Bool && !c.kimodo.b)) continue;
                const Json& fe = fg[c.name.c_str()];
                if (!fe.isObj()) fgNone++;
                else if (fe.str("h", "") == hex64(c.hash)) fgOk++;
                else { if (fgStale < 6) names += (fgStale ? "、" : "") + def.motionKeys[mi] + "/" + c.name; fgStale++; }
            }
        }
        if (fgStale) warn.push_back("鍛造的動作有 " + std::to_string(fgStale) + " 段過期（動作規格改過，這幾段會退回程序化動作）：" + names + (fgStale > 6 ? "…" : "") + "。重跑 mooso forge 更新");
    }
    size_t simJson = def.sim.toJson().dump().size();
    if (a.has("json")) {
        Json j = Json::obj();
        j.set("ok", true); j.set("title", def.title); j.set("mode", def.mode); j.set("camera", def.camMode);
        Json ja = Json::arr();
        for (auto& ar : def.sim.arch) { Json q = Json::obj(); q.set("name", ar.name); q.set("character", ar.character); q.set("style", ar.style); q.set("hero", ar.hero); q.set("shooter", ar.shooter); q.set("hp", (f64)ar.hp); ja.push(q); }
        Json jf = Json::obj(); jf.set("ok", fgOk); jf.set("stale", fgStale); jf.set("missing", fgNone); if (hasForge) j.set("forge", jf);
        j.set("props", (int)r.props.size()); j.set("propTriangles", (int)propTris); j.set("propBuildMs", propMs);
        j.set("archetypes", ja); j.set("moves", (int)def.sim.moves.size()); j.set("spawnTotal", total); j.set("objective", def.sim.objective); j.set("goal", def.sim.goal);
        Json jw = Json::arr(); for (auto& w : warn) jw.push(w); j.set("warnings", jw);
        printf("%s\n", j.dump(1).c_str());
        return 0;
    }
    printf("「%s」　模式 %s　鏡頭 %s　每秒 %d 步\n", def.title.c_str(), def.mode.c_str(), def.camMode.c_str(), def.sim.tickRate);
    printf("世界：±%.0f m（邊長 %.1f km）　節點 %.0f m × %d 層　分區 %zu　建築 %zu　道具種類 %zu\n", r.extent, r.extent * 2 / 1000, r.chunk, r.levels, r.zones.size(), r.rooms.size(), r.props.size());
    printf("人物 %zu 位：", def.characters.size());
    for (size_t i = 0; i < def.characters.size(); i++) printf("%s%s（%.2f m%s%s）", i ? "、" : "", def.characterNames[i].c_str(), def.characters[i].sk.height, def.characters[i].weapon.empty() ? "" : "，", def.characters[i].weapon.c_str());
    printf("\n角色原型 %zu 種：\n", def.sim.arch.size());
    for (size_t i = 0; i < def.sim.arch.size(); i++) {
        const SimArch& ar = def.sim.arch[i];
        printf("  %-10s %s%s 人物 %s　動作風格 %s　血 %.0f　走 %.1f 跑 %.1f m/s", ar.name.c_str(), ar.hero ? "[玩家] " : "", ar.shooter ? "[射擊] " : "", ar.character.c_str(), ar.style.c_str(), ar.hp, ar.walk, ar.run);
        if (ar.hero && !ar.shooter) printf("　輕攻擊 %zu 段、重攻擊 %zu 種", ar.light.size(), ar.heavy.size());
        for (auto& w : ar.weapons) printf("　武器 %s（彈匣 %d，每秒 %.0f 發）", w.name.c_str(), w.mag, w.rate);
        printf("\n");
    }
    printf("招式 %zu 個、子彈 %zu 種；出生點 %zu 個，共 %d 個敵人；目標：%s", def.sim.moves.size(), def.sim.proj.size(), def.sim.spawns.size(), total, def.sim.objective.c_str());
    if (def.sim.objective == "defeat") printf("（擊破 %d）", def.sim.goal);
    if (def.sim.timeLimit > 0) printf("（%.0f 秒）", def.sim.timeLimit);
    printf("\n玩家出生在 (%.1f, %.1f)，地面高度 %.2f m\n", def.spawnX, def.spawnZ, gy);
    if (hasForge) printf("鍛造的全身動作（forge.json）：%d 段可用、%d 段過期、%d 段沒有鍛造（用程序化動作）\n", fgOk, fgStale, fgNone);
    else printf("沒有鍛造資料（forge.json）：全身動作都是程序化的。有 Kimodo 的機器可以跑 mooso forge。\n");
    if (!r.props.empty()) printf("道具 %zu 種：共 %zu 個三角形（最多的一種 %zu），生成約 %.0f ms（最慢的是 %s，%.0f ms）\n", r.props.size(), propTris, propMax, propMs, slow.c_str(), slowMs);
    printf("規則資料 %zu 位元組；檢查花了 %.0f ms\n", simJson, nowMs() - t0);
    for (auto& w : warn) printf("注意：%s\n", w.c_str());
    printf(warn.empty() ? "沒有發現問題。\n" : "有 %zu 個地方要注意。\n", warn.size());
    return 0;
}

// ---------------------------------------------------------------- describe
static int cmdDescribe(const Args& a) {
    std::string home = engineHome(), topic = a.pos.empty() ? "index" : a.pos[0], text;
    for (char c : topic) if (!((c >= 'a' && c <= 'z') || c == '-')) { printf("沒有這個主題。\n"); return 1; }
    if (home.empty() || !readFile(home + "/docs/" + topic + ".md", text)) {
        printf("沒有「%s」這個主題。可用的主題：", topic.c_str());
        DIR* d = home.empty() ? nullptr : opendir((home + "/docs").c_str());
        if (d) { while (dirent* e = readdir(d)) { std::string n = e->d_name; if (n.size() > 3 && n.substr(n.size() - 3) == ".md") printf(" %s", n.substr(0, n.size() - 3).c_str()); } closedir(d); }
        printf("\n");
        return 1;
    }
    fwrite(text.data(), 1, text.size(), stdout);
    return 0;
}

// ---------------------------------------------------------------- bake：把世界烘成區域檔
// 一個區域檔裝 8×8 塊節點：<out>/r<層>_<rx>_<rz>.json，內容 {"v":1,"level":L,"rx":X,"rz":Z,"nodes":{"nx,nz":"base64"}}
// 靜態主機（包含 Nomen Land 的房間）就能當成世界的後端：前端走到哪裡抓到哪裡。
struct BakeStats { size_t files = 0, nodes = 0, bytes = 0; double ms = 0; };
bool bakeWorld(const Json& worldJson, const std::string& out, BakeStats& st, std::string* err, bool quiet) {
    WorldRecipe base;
    if (!base.load(worldJson, err)) return false;
    if (!mkdirs(out)) { *err = "建不了資料夾 " + out; return false; }
    const int RS = 8;
    struct Job { int level; i32 rx, rz; };
    std::vector<Job> jobs;
    for (int level = 0; level < base.levels; level++) {
        f64 size = base.nodeSize(level);
        i32 lim = (i32)mceil((f32)(base.extent / size));
        i32 r0 = (i32)mfloor((f32)(-lim) / RS), r1 = (i32)mfloor((f32)(lim - 1) / RS);
        for (i32 rz = r0; rz <= r1; rz++) for (i32 rx = r0; rx <= r1; rx++) jobs.push_back({level, rx, rz});
    }
    double t0 = nowMs();
    std::atomic<size_t> next{0}, files{0}, nodes{0}, bytes{0};
    std::atomic<bool> failed{false};
    unsigned nt = mmax(1u, mmin(std::thread::hardware_concurrency(), 16u));
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < nt; t++) pool.emplace_back([&]() {
        WorldRecipe r; std::string e;
        if (!r.load(worldJson, &e)) { failed = true; return; }
        std::vector<u8> buf;
        for (;;) {
            size_t i = next++;
            if (i >= jobs.size() || failed) break;
            const Job& jb = jobs[i];
            f64 size = r.nodeSize(jb.level);
            i32 lim = (i32)mceil((f32)(r.extent / size));
            std::string body = "{\"v\":1,\"level\":" + std::to_string(jb.level) + ",\"rx\":" + std::to_string(jb.rx) + ",\"rz\":" + std::to_string(jb.rz) + ",\"nodes\":{";
            int n = 0;
            for (i32 nz = jb.rz * RS; nz < (jb.rz + 1) * RS; nz++) for (i32 nx = jb.rx * RS; nx < (jb.rx + 1) * RS; nx++) {
                if (nx < -lim || nx >= lim || nz < -lim || nz >= lim) continue;
                NodeData nd; r.generate(jb.level, nx, nz, nd);
                encodeNode(nd, buf);
                body += (n ? ",\"" : "\"") + std::to_string(nx) + "," + std::to_string(nz) + "\":\"" + base64(buf.data(), buf.size()) + "\"";
                n++;
            }
            body += "}}";
            if (!n) continue;
            std::string file = out + "/r" + std::to_string(jb.level) + "_" + std::to_string(jb.rx) + "_" + std::to_string(jb.rz) + ".json";
            if (!writeFile(file, body)) { failed = true; break; }
            files++; nodes += (size_t)n; bytes += body.size();
        }
    });
    for (auto& th : pool) th.join();
    if (failed) { *err = "烘焙失敗（寫檔或配方有問題）"; return false; }
    st.files = files; st.nodes = nodes; st.bytes = bytes; st.ms = nowMs() - t0;
    if (!quiet) printf("世界烘好了：%zu 個區域檔、%zu 塊節點、%.1f MB，花了 %.1f 秒（%u 條執行緒）\n", st.files, st.nodes, st.bytes / 1048576.0, st.ms / 1000, nt);
    return true;
}
static int cmdBake(const Args& a) {
    if (a.pos.size() < 2) { printf("用法：mooso bake <game.json> <輸出資料夾>\n"); return 1; }
    Json pack; std::string err; BakeStats st;
    if (!loadPack(a.pos[0], pack, &err) || !bakeWorld(pack["world"], a.pos[1], st, &err, false)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    return 0;
}

// ---------------------------------------------------------------- export
static bool writeIndex(const std::string& home, const std::string& out, const std::string& title, const std::string& head, const std::string& scripts, const Json& boot, std::string* err) {
    std::string tpl;
    if (!readFile(home + "/platform/web/index.html", tpl)) { *err = "找不到 platform/web/index.html"; return false; }
    tpl = replaceAll(tpl, "{{TITLE}}", htmlEscape(title));
    tpl = replaceAll(tpl, "{{HEAD}}", head);
    tpl = replaceAll(tpl, "{{SCRIPTS}}", scripts);
    tpl = replaceAll(tpl, "{{BOOT}}", replaceAll(boot.dump(), "</", "<\\/"));
    if (!writeFile(out + "/index.html", tpl)) { *err = "寫不進 " + out + "/index.html"; return false; }
    return true;
}
static size_t dirBytes(const std::string& dir, size_t* count) {
    size_t total = 0;
    DIR* d = opendir(dir.c_str());
    if (!d) return 0;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        std::string p = dir + "/" + n;
        if (isDir(p)) total += dirBytes(p, count); else { total += (size_t)mmax(0L, fileSize(p)); if (count) (*count)++; }
    }
    closedir(d);
    return total;
}
static int cmdExport(const Args& a) {
    if (a.pos.size() < 3 || (a.pos[0] != "web" && a.pos[0] != "nomen" && a.pos[0] != "server")) {
        printf("用法：mooso export web|nomen|server <game.json> <輸出資料夾> [--world local|regions|service] [--multiplayer]\n"
               "  web     一個資料夾的靜態網頁，放到任何靜態主機就能玩\n"
               "  nomen   Nomen Land 房間的套件（前端＋房間後端 server.js）\n"
               "  server  Ubuntu 伺服器的部署包：後端程式＋網頁，世界由後端串流\n"
               "  --world local    世界配方放在遊戲包裡，瀏覽器自己算（預設：web、nomen）\n"
               "          regions  先把世界烘成區域檔，瀏覽器走到哪抓到哪（web、nomen、server 都能用）\n"
               "          service  世界由 mooso 後端當場算、串流給瀏覽器（預設：server）\n");
        return 1;
    }
    const std::string kind = a.pos[0], out = a.pos[2];
    std::string home = engineHome(), err;
    if (home.empty()) { printf("錯誤：找不到引擎的檔案。請設定環境變數 MOOSO_HOME 指到 mooso-engine 資料夾。\n"); return 1; }
    Json pack;
    if (!loadPack(a.pos[1], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    HeadlessWorld world; GameDef def;
    if (pack["world"].has("stream")) { printf("錯誤：請拿原始的 game.json 來匯出（這一份的 world 已經是 stream 表頭）。\n"); return 1; }
    if (!world.load(pack["world"], &err) || !def.build(pack, &world.recipe, &err, false)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    std::string wmode = a.get("world", kind == "server" ? "service" : "local");
    if (wmode != "local" && wmode != "regions" && wmode != "service") { printf("錯誤：--world 只能是 local、regions、service\n"); return 1; }
    if (wmode == "service" && kind != "server") { printf("錯誤：--world service 需要後端程式，只有 export server 能用；靜態主機請用 regions。\n"); return 1; }
    bool multi = a.has("multiplayer");
    if (multi && kind != "server") { printf("錯誤：--multiplayer 目前只有 export server 支援（Nomen Land 的多人要用 match，見 docs/deploy.md）。\n"); return 1; }
    std::string wasm = home + "/runtime/web/mooso.wasm";
    if (!isFile(wasm)) { printf("錯誤：找不到 %s。先執行 scripts/build-web.sh 把引擎編成 WebAssembly。\n", wasm.c_str()); return 1; }
    const std::string pub = kind == "server" ? out + "/public" : out;
    if (!mkdirs(pub)) { printf("錯誤：建不了資料夾 %s\n", pub.c_str()); return 1; }

    // 給瀏覽器的遊戲包：世界不是 local 時只留表頭（配方不外流）
    Json client = pack;
    Json boot = Json::obj();
    boot.set("pack", "game.json");
    if (wmode != "local") {
        Json w = Json::obj(); w.set("stream", world.recipe.header());
        client.set("world", w);
        Json src = Json::obj(); src.set("mode", wmode); src.set("url", wmode == "regions" ? "world/" : "/world");
        boot.set("world", src);
    }
    if (wmode == "regions") {
        BakeStats st;
        if (!bakeWorld(pack["world"], pub + "/world", st, &err, false)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    }
    if (!writeFile(pub + "/game.json", client.dump())) { printf("錯誤：寫不進 %s/game.json\n", pub.c_str()); return 1; }
    if (!copyFile(home + "/platform/web/mooso.js", pub + "/mooso.js")) { printf("錯誤：複製 mooso.js 失敗\n"); return 1; }

    std::string head, scripts;
    if (kind == "nomen") {
        // Nomen Land 的套件不能放 .wasm：把引擎用 base64 包進一個 .js
        std::string bin;
        readFile(wasm, bin);
        if (!writeFile(pub + "/engine.js", "globalThis.MOOSO_WASM=\"" + base64((const u8*)bin.data(), bin.size()) + "\";\n")) { printf("錯誤：寫不進 engine.js\n"); return 1; }
        head = "<script type=\"importmap\">{\"imports\": {\"nomen/room\": \"/sdk/v1/nomen/room.js\", \"nomen/site\": \"/sdk/v1/nomen/site.js\"}}</script>\n";
        scripts = "<script src=\"engine.js\"></script>\n";
        boot.set("scores", "nomen");
        if (!copyFile(home + "/platform/nomen/server.js", pub + "/server.js")) { printf("錯誤：複製 server.js 失敗\n"); return 1; }
        mkdirs(pub + "/dev/src");
        writeFile(pub + "/dev/src/game.json", withoutForge(pack).dump(1));
        if (pack.has("forge")) writeFile(pub + "/dev/src/forge.json", pack["forge"].dump(1));
        writeFile(pub + "/dev/README.md", "# " + def.title + "\n\n用 mooso-engine " + MOOSO_VERSION + " 匯出（`mooso export nomen`）。\n\n"
                  "- `index.html`、`mooso.js`：頁面與瀏覽器外殼\n- `engine.js`：引擎本體（WebAssembly，用 base64 包在 JS 裡）\n- `game.json`：遊戲包（人物、動作、角色、世界）\n"
                  "- `server.js`：房間在伺服器上的程式（排行榜）\n" + (wmode == "regions" ? "- `world/`：預先烘好的世界區域檔，走到哪抓到哪\n" : "") +
                  "- `dev/src/game.json`：原始的遊戲包；要修改就改它，再重新匯出\n");
    } else {
        boot.set("wasm", "mooso.wasm");
        if (!copyFile(wasm, pub + "/mooso.wasm")) { printf("錯誤：複製 mooso.wasm 失敗\n"); return 1; }
    }
    if (kind == "server") {
        boot.set("scores", "http");
        if (multi) { Json n = Json::obj(); n.set("mode", "ws"); n.set("url", "/play"); boot.set("net", n); }
        if (!writeFile(out + "/game.json", withoutForge(pack).dump(1))) { printf("錯誤：寫不進 %s/game.json\n", out.c_str()); return 1; }
        mkdirs(out + "/data");
        // 後端程式：優先放不依賴任何函式庫的 mooso-server
        std::string self, exe;
        { char buf[4096]; ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1); if (n > 0) self.assign(buf, (size_t)n); }
        for (const std::string& c : {dirOf(self) + "/mooso-server", home + "/build/mooso-server", self}) if (isFile(c)) { exe = c; break; }
        bool isStatic = exe.size() > 12 && exe.substr(exe.size() - 12) == "mooso-server";
        // 先寫到旁邊再換上去：舊的那一支正在跑也換得掉
        bool exeOk = !exe.empty() && copyFile(exe, out + "/mooso-server.new") && chmod((out + "/mooso-server.new").c_str(), 0755) == 0 && rename((out + "/mooso-server.new").c_str(), (out + "/mooso-server").c_str()) == 0;
        if (!exeOk) printf("注意：沒有把後端程式放進部署包（找不到 mooso-server，或寫不進去）。請自己把 build/mooso-server 複製到 %s/。\n", out.c_str());
        std::string unit = "[Unit]\nDescription=mooso game server (" + def.title + ")\nAfter=network.target\n\n[Service]\nType=simple\nWorkingDirectory=/opt/mooso/game\n"
                           "ExecStart=/opt/mooso/game/mooso-server serve /opt/mooso/game --port 8080" + std::string(multi ? "" : " --no-multiplayer") + "\nRestart=on-failure\nRestartSec=2\n"
                           "User=mooso\nNoNewPrivileges=true\nProtectSystem=strict\nReadWritePaths=/opt/mooso/game/data\nProtectHome=true\nPrivateTmp=true\n\n[Install]\nWantedBy=multi-user.target\n";
        writeFile(out + "/mooso.service", unit);
        writeFile(out + "/README.md", "# " + def.title + "：伺服器部署包\n\n用 mooso-engine " + MOOSO_VERSION + " 匯出（`mooso export server`）。\n\n"
                  "## 內容\n\n- `mooso-server`：後端程式" + std::string(isStatic ? "（靜態連結，不需要安裝任何函式庫，也不需要顯示卡）" : "（注意：這一份不是靜態連結的版本，目標機器要有相同的系統函式庫）") + "\n"
                  "- `game.json`：完整的遊戲包（含世界配方，只留在伺服器）\n- `public/`：給瀏覽器的檔案\n- `data/`：伺服器寫的資料（排行榜）\n- `mooso.service`：systemd 設定範例\n\n"
                  "## 直接跑\n\n```\n./mooso-server serve . --port 8080\n```\n\n然後用瀏覽器開 `http://<這台機器>:8080/`。\n\n"
                  "## 裝成服務（Ubuntu）\n\n```\nsudo useradd --system --home /opt/mooso mooso\nsudo mkdir -p /opt/mooso && sudo cp -r . /opt/mooso/game && sudo chown -R mooso: /opt/mooso\n"
                  "sudo cp mooso.service /etc/systemd/system/ && sudo systemctl daemon-reload && sudo systemctl enable --now mooso\n```\n\n"
                  "對外服務請放在 nginx 或 Caddy 後面（由它處理 https 與 wss），把 `/` 整個轉給 `127.0.0.1:8080`，並記得轉送 WebSocket 的 Upgrade 標頭。\n\n"
                  "## 後端提供什麼\n\n- `GET /world/node/<層>/<x>/<z>`：世界的一塊（當場算、壓縮後送出）\n- `GET /api/scores`、`POST /api/score`：排行榜\n- `GET /api/info`、`GET /healthz`：狀態\n" +
                  (multi ? "- WebSocket `/play`：多人合作，規則在伺服器跑\n" : ""));
    }
    if (!writeIndex(home, pub, def.title, head, scripts, boot, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }

    size_t count = 0, bytes = dirBytes(out, &count);
    printf("匯出完成（%s，世界：%s%s）：%s　%zu 個檔案、%.2f MB\n", kind.c_str(), wmode.c_str(), multi ? "，多人" : "", out.c_str(), count, bytes / 1048576.0);
    if (kind == "nomen") {
        long idx = fileSize(pub + "/index.html"), eng = fileSize(pub + "/engine.js");
        printf("Nomen Land 的限制：套件 200 MiB／2000 檔／單檔 50 MiB、index.html 2 MiB → 這一包 %.2f MiB／%zu 檔，engine.js %.2f MiB，index.html %ld 位元組：%s\n",
               bytes / 1048576.0, count, eng / 1048576.0, idx, bytes < (200u << 20) && count <= 2000 && eng < (50 << 20) ? "符合" : "超過了，請縮小世界或改用 --world local");
        printf("上傳：把 %s 整個資料夾放進 living room（put_room_files）。先用試播房（trial）確認再上線。\n", out.c_str());
        if (!(bytes < (200u << 20) && count <= 2000)) return 1;
    } else if (kind == "web") {
        printf("試玩：mooso serve %s --port 8080（或任何靜態主機），然後開 http://localhost:8080/\n", out.c_str());
    } else {
        printf("執行：%s/mooso-server serve %s --port 8080　（部署方式見 %s/README.md）\n", out.c_str(), out.c_str(), out.c_str());
    }
    return 0;
}

// ---------------------------------------------------------------- serve
static GameServer* g_server = nullptr;
static void onSignal(int) { if (g_server) g_server->stop = true; }
static int cmdServe(const Args& a) {
    if (a.pos.empty()) { printf("用法：mooso serve <資料夾> [--port 8080] [--host 0.0.0.0] [--no-multiplayer] [--max-players 8] [--quiet]\n  <資料夾>：mooso export server 的輸出，或 mooso export web 的輸出（只當靜態主機）\n"); return 1; }
    ServerOptions o;
    o.root = a.pos[0]; o.port = a.geti("port", 8080); o.host = a.get("host", "0.0.0.0");
    o.multiplayer = !a.has("no-multiplayer"); o.maxPlayers = mclamp(a.geti("max-players", 8), 1, 64); o.quiet = a.has("quiet");
    std::string err;
    // export web 的輸出沒有 public/：就把整個資料夾當靜態網站
    if (!isDir(o.root + "/public") && isFile(o.root + "/index.html")) {
        NetServer net;
        std::string root = o.root;
        net.onHttp = [&](const HttpRequest& rq, HttpResponse& rs) {
            std::string p = rq.path;
            if (p.empty() || p[0] != '/' || p.find("..") != std::string::npos || p.find("/.") != std::string::npos) { rs.status = 403; return; }
            if (p.back() == '/') p += "index.html";
            if (!isFile(root + p) || !readFile(root + p, rs.body)) { rs.status = 404; rs.body = "not found\n"; return; }
            rs.type = mimeType(p); rs.headers.push_back({"Cache-Control", "no-cache"});
        };
        if (!net.listen(o.host, o.port, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
        printf("靜態網站：http://localhost:%d/　（Ctrl+C 結束）\n", net.port()); fflush(stdout);
        static bool stop = false;
        signal(SIGINT, [](int) { stop = true; }); signal(SIGTERM, [](int) { stop = true; });
        while (!stop) net.poll(250);
        return 0;
    }
    GameServer srv;
    if (!srv.init(o, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    g_server = &srv;
    signal(SIGINT, onSignal); signal(SIGTERM, onSignal);
    srv.run();
    printf("伺服器結束。\n");
    return 0;
}

// ---------------------------------------------------------------- 入口
static void usage() {
    printf("mooso %s：程式化生成人物、動作、世界的動作／射擊遊戲引擎\n\n"
           "  mooso new <資料夾> [--template action|shooter]     從範本開一個新遊戲\n"
           "  mooso check <game.json>                            檢查遊戲包，列出內容與要注意的地方\n"
           "  mooso describe [主題]                              查遊戲包怎麼寫（pack、character、prop、motion、forge、world、deploy…）\n"
#ifndef MOOSO_NO_GFX
           "  mooso character <game.json> <人物> <out.png>       把人物畫出來看（五個角度）\n"
           "  mooso prop <規格.json|game.json> <out.png>         把一個道具或自己組的物件畫出來看（含遠近版本）\n"
           "  mooso motion <game.json> <原型> <動作> <out.png>   把一段動作畫成連續格\n"
           "  mooso shot <game.json> <out.png> [--at x,z …]      世界的截圖\n"
           "  mooso run <game.json> [--bot|--script s.json]      不開視窗跑一場，輸出統計與截圖\n"
           "  mooso fly <game.json> [--speed 40]                 高速飛越世界，量串流會不會破洞、會不會卡\n"
#endif
           "  mooso forge <game.json> [--list]                   用 Kimodo 把程序化動作鍛造成全身動作（要另外建 mooso-kimodo）\n"
           "  mooso bake <game.json> <資料夾>                    把世界烘成可以串流的區域檔\n"
           "  mooso export web|nomen|server <game.json> <資料夾> 匯出：靜態網頁／Nomen Land 房間／Ubuntu 伺服器\n"
           "  mooso serve <資料夾> [--port 8080]                 後端：網頁、世界串流、排行榜、多人房間\n"
           "  mooso version\n\n每個指令不帶參數執行會印出它的用法。\n", MOOSO_VERSION);
}
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc < 2) { usage(); return 1; }
    std::string cmd = argv[1];
    Args a = parseArgs(argc, argv, 2);
    if (cmd == "new") return cmdNew(a);
    if (cmd == "check") return cmdCheck(a);
    if (cmd == "describe") return cmdDescribe(a);
    if (cmd == "bake") return cmdBake(a);
    if (cmd == "forge") return cmdForge(a);
    if (cmd == "export") return cmdExport(a);
    if (cmd == "serve") return cmdServe(a);
    if (cmd == "version" || cmd == "--version") { printf("mooso %s\n", MOOSO_VERSION); return 0; }
#ifndef MOOSO_NO_GFX
    if (cmd == "shot") return cmdShot(a);
    if (cmd == "character") return cmdCharacter(a);
    if (cmd == "prop") return cmdProp(a);
    if (cmd == "motion") return cmdMotion(a);
    if (cmd == "run") return cmdRun(a);
    if (cmd == "fly") return cmdFly(a);
#else
    if (cmd == "shot" || cmd == "character" || cmd == "prop" || cmd == "motion" || cmd == "run" || cmd == "fly") { printf("這個版本（mooso-server）不含繪圖功能；請用完整版的 mooso 執行 %s。\n", cmd.c_str()); return 1; }
#endif
    if (cmd == "help" || cmd == "--help" || cmd == "-h") { usage(); return 0; }
    printf("沒有「%s」這個指令。\n\n", cmd.c_str());
    usage();
    return 1;
}
