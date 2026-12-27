// mooso forge：在算力夠的機器上，用 Kimodo 把遊戲包裡的程序化動作鍛造成全身動作。
// 結果寫在遊戲包旁邊的 forge.json；之後 check／motion／run／export 都會自動帶上它，執行期不需要 Kimodo。
// 跑模型的是另外建置的工作程式 mooso-kimodo（scripts/build-kimodo.sh）；引擎本體沒有任何相依。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>

#include "cli.h"
#include "../engine/anim/kimodo.h"
#include "../engine/app/game.h"
#include "../engine/world/recipe.h"

using namespace mo;

std::string dirOf(const std::string& p);
long fileSize(const std::string& p);

namespace {

const u64 FORGE_VERSION = 4;        // 改了鍛造的算法就加一：舊的結果會重做

double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void fnv(u64& h, const void* p, size_t n) {
    const u8* b = (const u8*)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; }
}
u64 hashText(const std::string& s) { u64 h = 1469598103934665603ULL; fnv(h, s.data(), s.size()); return h; }
void hashF(u64& h, f32 v, f32 q) { i32 i = (i32)mfloor(v / q + 0.5f); fnv(h, &i, 4); }

// 放進 shell 指令的路徑：用單引號包起來；路徑裡有單引號就不收
bool shq(const std::string& p, std::string& out) {
    if (p.find('\'') != std::string::npos || p.find('\n') != std::string::npos) return false;
    out = "'" + p + "'";
    return true;
}
bool readF32(const std::string& path, std::vector<f32>& out) {
    std::string d;
    if (!readFile(path, d) || d.size() % 4) return false;
    out.resize(d.size() / 4);
    memcpy(out.data(), d.data(), d.size());
    return true;
}
bool writeF32(const std::string& path, const std::vector<f32>& v) { return writeFile(path, v.data(), v.size() * 4); }
std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) { if (c == ',') { if (!cur.empty()) out.push_back(cur); cur.clear(); } else cur.push_back(c); }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
bool inList(const std::vector<std::string>& l, const std::string& s) { return std::find(l.begin(), l.end(), s) != l.end(); }

struct Job {
    ForgeJob fj;
    std::string set, clip, style, prompt, emb, dir;
    u64 finger = 0;
    int motion = -1, index = -1;
    ForgeTake best;
    bool done = false;
    int got = 0;
};

// 讀一行（去掉換行）
bool readLine(FILE* f, std::string& out) {
    out.clear();
    char buf[1024];
    while (fgets(buf, sizeof buf, f)) {
        out += buf;
        if (!out.empty() && out.back() == '\n') { out.pop_back(); return true; }
    }
    return !out.empty();
}

}  // namespace

int cmdForge(const Args& a) {
    if (a.pos.empty()) {
        printf("用法：mooso forge <game.json|資料夾> [--list] [--set 動作庫,…] [--clip 動作,…] [--seeds 4] [--steps 50] [--force]\n"
               "                   [--kimodo <kimodo.cpp 的資料夾>] [--gpu <第幾張顯示卡>] [--text cpu|gpu] [--threads 10] [--exact] [--keep <資料夾>]\n"
               "  用 Kimodo（文字→動作的擴散模型）替遊戲包裡的程序化動作補上自然的全身動作，寫到遊戲包旁邊的 forge.json。\n"
               "  程序化動作是編排（時間、位移、武器的路線、打擊判定），鍛造不會改它；Kimodo 補的是重心、步法、腰與肩、空著的手。\n"
               "  之後 mooso motion／run／export 會自動用鍛造過的動作；刪掉 forge.json 就回到純程序化。\n\n"
               "  --list     只列出會鍛造哪些動作、給 Kimodo 的英文描述、要生成幾格，不跑模型。\n"
               "  --set／--clip  只做指定的動作庫（原型的 motions 名字）或動作。\n"
               "  --all      連遊戲沒用到的內建動作也做（預設只做基本動作欄位與各原型的招式）。\n"
               "  --seeds    每段動作試幾個種子（留分數最好的）；--steps：擴散步數。\n"
               "  --force    已經做過、規格也沒變的也重做。\n"
               "  --gpu      取樣用哪一張顯示卡（Vulkan 的編號）；--text：文字編碼器跑在哪（它要 8 GB 顯存，預設用 CPU）。\n"
               "  --exact    取樣時關掉顯示卡的半精度加速（慢很多，姿勢差異很小）。\n"
               "  --keep     把約束與模型原始的輸出留在這個資料夾；下次用同一個資料夾，約束沒變的就不重跑模型，只重做後處理。\n"
               "  --opt      臨時改設定，例如 --opt pull=0.5,stretch=1.5,keyEvery=4（欄位和動作規格裡的 \"kimodo\": {…} 相同）。\n\n"
               "  需要：build/mooso-kimodo（scripts/build-kimodo.sh）與 Kimodo 的模型檔。動作規格怎麼寫見 mooso describe forge。\n");
        return 1;
    }
    double t0 = nowSec();
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    if (pack["world"].has("stream")) { printf("錯誤：請用原始的 game.json（這一份是匯出後給瀏覽器的）。\n"); return 1; }
    const std::string packDir = isDir(a.pos[0]) ? a.pos[0] : dirOf(a.pos[0]);
    const std::string forgePath = packDir + "/forge.json";
    WorldRecipe recipe;
    recipe.load(pack["world"], &err);
    GameDef def;
    if (!def.build(pack, &recipe, &err, true)) { printf("錯誤：%s\n", err.c_str()); return 1; }

    // 已經有的結果
    Json old = Json::obj();
    { std::string t, e; if (readFile(forgePath, t)) { Json j = Json::parse(t, &e); if (e.empty() && j.isObj()) old = j; } }

    // --opt key=value,…：臨時改鍛造的設定（和動作規格裡的 "kimodo": {…} 同樣的欄位），試參數用
    Json optOver = Json::obj();
    for (auto& kv : splitCsv(a.get("opt", ""))) {
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        char* end = nullptr;
        double num = strtod(v.c_str(), &end);
        if (end && *end == 0 && !v.empty()) optOver.set(k, Json(num)); else if (v == "true" || v == "false") optOver.set(k, Json(v == "true")); else optOver.set(k, Json(v));
    }
    // ── 找出要做的動作
    std::vector<std::string> onlySet = splitCsv(a.get("set", "")), onlyClip = splitCsv(a.get("clip", ""));
    std::vector<Job> jobs;
    jobs.reserve(512);
    int skippedNoPrompt = 0, upToDate = 0, total = 0;
    std::vector<std::string> noPrompt;
    for (size_t mi = 0; mi < def.motions.size(); mi++) {
        int ai = -1;
        for (size_t k = 0; k < def.arch.size(); k++) if (def.arch[k].motion == (int)mi) { ai = (int)k; break; }
        if (ai < 0) continue;
        const SimArch& sa = def.sim.arch[ai];
        const std::string& key = def.motionKeys[mi];
        std::string setName = key.substr(key.find('|') + 1);
        if (!onlySet.empty() && !inList(onlySet, setName) && !inList(onlySet, sa.style) && !inList(onlySet, key)) continue;
        const Json& setSpec = pack["motions"][setName.c_str()]["kimodo"];
        if (setSpec.type == Json::Bool && !setSpec.b) continue;
        const Character& ch = def.characters[def.arch[ai].character];
        // 遊戲真的會用到的動作：基本動作的欄位（idle、walk…）與各原型的招式。內建動作庫裡沒用到的不做（--all 才做）
        std::vector<u8> used(def.motions[mi].clips.size(), 0);
        for (size_t k = 0; k < def.arch.size(); k++) {
            if (def.arch[k].motion != (int)mi) continue;
            for (int c : def.sim.arch[k].clip) if (c >= 0) used[c] = 1;
            std::string pre = def.sim.arch[k].name + ":";
            for (auto& m : def.sim.moves) if (m.name.rfind(pre, 0) == 0 && m.clip >= 0 && m.clip < (int)used.size()) used[m.clip] = 1;
        }
        for (size_t ci = 0; ci < def.motions[mi].clips.size(); ci++) {
            const Clip& c = def.motions[mi].clips[ci];
            if (!onlyClip.empty() && !inList(onlyClip, c.name)) continue;
            if (c.kimodo.type == Json::Bool && !c.kimodo.b) continue;
            if (!used[ci] && !a.has("all") && onlyClip.empty() && !c.kimodo.isObj()) continue;
            total++;
            std::string prompt = forgePrompt(c, sa.style);
            if (prompt.empty()) { skippedNoPrompt++; noPrompt.push_back(setName + "/" + c.name); continue; }
            Job j;
            j.set = key; j.clip = c.name; j.style = sa.style; j.prompt = prompt; j.motion = (int)mi; j.index = (int)ci;
            j.fj.clip = &c; j.fj.sk = &ch.sk;
            j.fj.o.read(setSpec); j.fj.o.read(c.kimodo);
            j.fj.o.prompt = prompt;
            j.fj.o.read(optOver);
            if (a.has("seeds")) j.fj.o.seeds = a.geti("seeds", 4);
            if (a.has("steps")) j.fj.o.steps = a.geti("steps", 50);
            j.fj.o.seeds = mclamp(j.fj.o.seeds, 1, 32); j.fj.o.steps = mclamp(j.fj.o.steps, 4, 1000);
            // 這段動作在遊戲裡的根運動（招式會另外加衝刺、騰空）
            std::string mname = sa.name + ":" + c.name;
            for (auto& m : def.sim.moves) if (m.name == mname && m.root.size() >= 8) {
                for (size_t k = 0; k + 3 < m.root.size(); k += 4) j.fj.track.push_back({m.root[k], m.root[k + 1], m.root[k + 2], m.root[k + 3]});
                j.fj.trackRate = (f32)def.sim.tickRate;
                break;
            }
            if (!forgePlan(j.fj, &err)) { printf("  略過 %s/%s：%s\n", setName.c_str(), c.name.c_str(), err.c_str()); continue; }
            // 指紋：規格、描述、設定、骨架、根運動都一樣就不用重做
            u64 h = FORGE_VERSION;
            fnv(h, &c.hash, 8); fnv(h, prompt.data(), prompt.size());
            const ForgeOpts& o = j.fj.o;
            i32 oi[8] = {o.seeds, o.steps, o.release, o.keyEvery, o.pre, o.post, o.cycles, (i32)(o.feet ? 1 : 0) | (o.look ? 2 : 0)};
            fnv(h, oi, sizeof oi); fnv(h, o.arms.data(), o.arms.size());
            for (f32 v : {o.textCfg, o.conCfg, o.pull, o.stretch, o.lookPull, o.pitchLo, o.pitchHi, o.rootPull}) hashF(h, v, 1e-3f);
            for (char ch : o.loop) h = (h ^ (u8)ch) * 0x100000001b3ULL;
            for (int b = 0; b < B_BODY; b++) { hashF(h, ch.sk.rest[b].x, 1e-4f); hashF(h, ch.sk.rest[b].y, 1e-4f); hashF(h, ch.sk.rest[b].z, 1e-4f); }
            for (auto& r : j.fj.track) { hashF(h, r.fwd, 1e-3f); hashF(h, r.side, 1e-3f); hashF(h, r.up, 1e-3f); hashF(h, r.yaw, 1e-3f); }
            if (j.fj.trimmed > 0) for (auto& r : j.fj.root) { hashF(h, r.fwd, 1e-3f); hashF(h, r.side, 1e-3f); }      // 根路線被限速過：限速後的路線也算進指紋
            for (auto& fr : c.frames) for (int k = 0; k < RP_COUNT; k++) hashF(h, fr[k], 1e-3f);
            j.finger = h;
            const Json& prev = old["sets"][key.c_str()][c.name.c_str()];
            if (!a.has("force") && prev.isObj() && prev.str("f", "") == hex64(h) && prev.str("h", "") == hex64(c.hash)) { upToDate++; continue; }
            jobs.push_back(std::move(j));
        }
    }
    if (a.has("list")) {
        printf("%s：%d 段動作，%d 段沒有描述（不鍛造），%d 段已經是最新的，%zu 段要做。\n", def.title.c_str(), total, skippedNoPrompt, upToDate, jobs.size());
        for (auto& j : jobs)
        {
            std::string sp;
            if (j.fj.trimmed > 0) { char b2[96]; snprintf(b2, sizeof(b2), "　根最快 %.1f m/s，限速後少跑 %.1f m", j.fj.topSpeed, j.fj.trimmed); sp = b2; }
            printf("  %-22s %-12s 生成 %3d 格%s（放慢 %.2f 倍）%s　%s\n", j.set.c_str(), j.clip.c_str(), j.fj.T, j.fj.clip->loop ? "，循環" : "", j.fj.stretch, sp.c_str(), j.prompt.c_str());
        }
        if (!noPrompt.empty()) {
            printf("沒有描述的動作（在動作規格裡加 \"kimodo\": {\"prompt\": \"A person …\"} 就會鍛造）：\n ");
            for (auto& s : noPrompt) printf(" %s", s.c_str());
            printf("\n");
        }
        return 0;
    }
    if (jobs.empty()) { printf("沒有要鍛造的動作（%d 段已經是最新的，%d 段沒有描述）。要重做請加 --force。\n", upToDate, skippedNoPrompt); return 0; }

    // ── 工作程式與模型檔
    const char* home = getenv("HOME");
    std::string kdir = a.get("kimodo", getenv("KIMODO_DIR") ? getenv("KIMODO_DIR") : std::string(home ? home : ".") + "/projects/media-engine/kimodo/kimodo.cpp");
    std::string model = a.get("model", kdir + "/models/kimodo-soma-rp-v1.1-f32.gguf"), text = a.get("text-model", kdir + "/Llama-3-Kimodo-Q8_0.gguf");
    std::string worker = a.get("worker", "");
    if (worker.empty()) {
        char buf[4096]; ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
        std::string exeDir = n > 0 ? dirOf(std::string(buf, (size_t)n)) : ".";
        for (const std::string& c : {exeDir + "/mooso-kimodo", engineHome() + "/build/mooso-kimodo"}) if (isFile(c)) { worker = c; break; }
    }
    if (worker.empty() || !isFile(worker)) { printf("錯誤：找不到工作程式 mooso-kimodo。先執行 scripts/build-kimodo.sh <kimodo.cpp 的資料夾> 把它建起來。\n"); return 1; }
    if (!isFile(model)) { printf("錯誤：找不到動作模型 %s（用 --kimodo 指定 kimodo.cpp 的資料夾，或 --model 直接指定檔案）。\n", model.c_str()); return 1; }
    std::string cache = a.get("cache", "");
    if (cache.empty()) { const char* x = getenv("XDG_CACHE_HOME"); cache = x && *x ? std::string(x) + "/mooso" : std::string(home ? home : ".") + "/.cache/mooso"; }
    bool keep = a.has("keep");
    std::string work = keep ? a.get("keep", "") : cache + "/forge-" + std::to_string((long)getpid());
    if (!mkdirs(cache + "/emb") || !mkdirs(work)) { printf("錯誤：建不了暫存資料夾 %s\n", work.c_str()); return 1; }
    std::string qWorker, qModel, qText, qWork;
    if (!shq(worker, qWorker) || !shq(model, qModel) || !shq(text, qText) || !shq(work, qWork)) { printf("錯誤：路徑裡不能有單引號。\n"); return 1; }

    // ── 文字 → 向量（照描述的內容快取，做過的不用再做）
    std::vector<std::string> need;
    for (auto& j : jobs) {
        j.emb = cache + "/emb/" + hex64(hashText(j.prompt)) + ".f32";
        if (!isFile(j.emb) && !inList(need, j.prompt)) need.push_back(j.prompt);
    }
    if (!need.empty()) {
        if (!isFile(text)) { printf("錯誤：找不到文字編碼器 %s（用 --text-model 指定）。\n", text.c_str()); return 1; }
        std::string req;
        for (size_t i = 0; i < need.size(); i++) {
            std::string pf = work + "/prompt" + std::to_string(i) + ".txt";
            writeFile(pf, need[i]);
            req += pf + "\t" + cache + "/emb/" + hex64(hashText(need[i])) + ".f32\n";
        }
        writeFile(work + "/encode.txt", req);
        bool cpu = a.get("text", "cpu") != "gpu";
        std::string cmd = (cpu ? "KIMODO_BACKEND=cpu KIMODO_THREADS=" + std::to_string(mclamp(a.geti("threads", 10), 1, 256)) + " " : std::string()) +
                          (a.has("gpu") && !cpu ? "GGML_VK_VISIBLE_DEVICES=" + std::to_string(a.geti("gpu", 0)) + " " : std::string()) +
                          qWorker + " encode " + qText + " < " + qWork + "/encode.txt 2> " + qWork + "/encode.log";
        printf("編碼 %zu 句動作描述（%s）…\n", need.size(), cpu ? "CPU" : "顯示卡");
        FILE* p = popen(cmd.c_str(), "r");
        if (!p) { printf("錯誤：啟動不了 mooso-kimodo\n"); return 1; }
        std::string line; size_t ok = 0;
        while (readLine(p, line)) { if (line.rfind("OK", 0) == 0) ok++; else printf("  編碼失敗：%s\n", line.c_str()); }
        int rc = pclose(p);
        if (ok != need.size()) { printf("錯誤：文字編碼沒有全部完成（%zu／%zu，結束碼 %d）。記錄在 %s/encode.log\n", ok, need.size(), rc, work.c_str()); return 1; }
    }

    // ── 取樣
    std::string req;
    struct Ref { int job, seed; };
    std::vector<Ref> order;
    int failed = 0, reused = 0;
    // 一次取樣的結果 → 後處理、評分，留下最好的
    auto finish = [&](Job& j, int seed) {
        j.got++;
        std::vector<f32> root, rot;
        std::string d = j.dir + "/s" + std::to_string(seed);
        ForgeTake take;
        if (readF32(d + "/root_positions.f32", root) && readF32(d + "/local_rotations_xyzw.f32", rot) && (int)root.size() == j.fj.T * 3 && (int)rot.size() == j.fj.T * SOMA_J * 4 &&
            forgeFinish(j.fj, root.data(), rot.data(), j.fj.T, take)) {
            take.seed = seed;
            if (!j.done || take.total < j.best.total) { j.best = std::move(take); j.done = true; }
        } else if (!take.note.empty()) printf("  %s/%s 種子 %d 不用：%s\n", j.set.c_str(), j.clip.c_str(), seed, take.note.c_str());
        else { failed++; printf("  %s/%s 種子 %d：讀不到結果\n", j.set.c_str(), j.clip.c_str(), seed); }
        if (j.got == j.fj.o.seeds && j.done) {
            if (j.best.period)
                printf("  %-22s %-12s 種子 %d　自然循環：一圈 %d 格（編排 %d 格）　接縫 %.1f 公分　步幅 %.0f 公分　滑步 %.2f　抖動 %.1f　搆不到 %.1f　挪武器 %.1f 公分\n", j.set.c_str(), j.clip.c_str(), j.best.seed,
                       j.best.period, j.fj.N - 1, j.best.loopErr * 100, j.best.stride * 100, j.best.slip, j.best.jerk, j.best.miss * 100, j.best.fit * 100);
            else
                printf("  %-22s %-12s 種子 %d　手 %.1f 公分（關鍵格 %.1f）　骨盆 %.1f　滑步 %.2f　抖動 %.1f　搆不到 %.1f　挪武器 %.1f　離根 %.1f 公分\n", j.set.c_str(), j.clip.c_str(), j.best.seed,
                       j.best.all * 100, j.best.key * 100, j.best.rootErr * 100, j.best.slip, j.best.jerk, j.best.miss * 100, j.best.fit * 100, j.best.lag * 100);
        } else if (j.got == j.fj.o.seeds) printf("  %-22s %-12s 每個種子都不能用，這段維持程序化的動作。\n", j.set.c_str(), j.clip.c_str());
    };
    for (size_t i = 0; i < jobs.size(); i++) {
        Job& j = jobs[i];
        std::string tag = j.set + "." + j.clip;
        for (auto& ch : tag) if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-')) ch = '_';
        j.dir = work + "/" + tag;
        mkdirs(j.dir);
        const ForgeOpts& o = j.fj.o;
        char head[256];
        snprintf(head, sizeof head, "%d\t%d\t%g\t%g\t%g\t%g,%g\t%d\t", o.steps, j.fj.T, o.textCfg, o.conCfg, j.fj.heading0, o.pull, j.fj.rootPull, o.release);
        // --keep 的資料夾裡已經有同一份約束、同一句描述、同樣設定取樣出來的結果：直接拿來用（改後處理時不必重跑模型）
        std::string sig = std::string(head) + j.prompt + "\n", oldSig, oldObs, oldMask;
        bool same = keep && readFile(j.dir + "/request.txt", oldSig) && oldSig == sig && readFile(j.dir + "/obs.f32", oldObs) && readFile(j.dir + "/mask.f32", oldMask) &&
                    oldObs.size() == j.fj.obs.size() * 4 && memcmp(oldObs.data(), j.fj.obs.data(), oldObs.size()) == 0 && oldMask.size() == j.fj.mask.size() * 4 && memcmp(oldMask.data(), j.fj.mask.data(), oldMask.size()) == 0;
        if (!same && (!writeF32(j.dir + "/obs.f32", j.fj.obs) || !writeF32(j.dir + "/mask.f32", j.fj.mask) || !writeFile(j.dir + "/request.txt", sig))) { printf("錯誤：寫不進 %s\n", j.dir.c_str()); return 1; }
        for (int s = 1; s <= o.seeds; s++) {
            std::string d = j.dir + "/s" + std::to_string(s);
            if (same && fileSize(d + "/root_positions.f32") == (long)j.fj.T * 12 && fileSize(d + "/local_rotations_xyzw.f32") == (long)j.fj.T * SOMA_J * 16) { reused++; finish(j, s); continue; }
            req += std::to_string(s) + "\t" + head + j.emb + "\t" + j.dir + "/obs.f32\t" + j.dir + "/mask.f32\t" + d + "\n";
            order.push_back({(int)i, s});
        }
    }
    size_t at = 0;
    int rc = 0;
    if (!order.empty()) {
        writeFile(work + "/sample.txt", req);
        std::string cmd = (a.has("gpu") ? "GGML_VK_VISIBLE_DEVICES=" + std::to_string(a.geti("gpu", 0)) + " " : std::string()) + (a.has("exact") ? "" : "KMD_FAST=1 ") +
                          qWorker + " sample " + qModel + " < " + qWork + "/sample.txt 2> " + qWork + "/sample.log";
        printf("鍛造 %zu 段動作，共 %zu 次取樣%s…\n", jobs.size(), order.size(), reused ? "（其餘的沿用上次留下的結果）" : "");
        FILE* p = popen(cmd.c_str(), "r");
        if (!p) { printf("錯誤：啟動不了 mooso-kimodo\n"); return 1; }
        std::string line;
        while (at < order.size() && readLine(p, line)) {
            Ref r = order[at++];
            Job& j = jobs[r.job];
            if (line.rfind("OK", 0) != 0) { j.got++; failed++; printf("  %s/%s 種子 %d 失敗：%s\n", j.set.c_str(), j.clip.c_str(), r.seed, line.c_str()); }
            else finish(j, r.seed);
        }
        rc = pclose(p);
        if (at < order.size()) printf("錯誤：工作程式中途停了（做了 %zu／%zu 次，結束碼 %d）。記錄在 %s/sample.log\n", at, order.size(), rc, work.c_str());
    } else printf("鍛造 %zu 段動作：全部沿用上次留下的取樣結果，只重做後處理。\n", jobs.size());

    // ── 寫 forge.json：留下還對得上的舊結果，加上這次做的
    Json sets = Json::obj();
    for (size_t mi = 0; mi < def.motions.size(); mi++) {
        const std::string& key = def.motionKeys[mi];
        Json s = Json::obj();
        for (auto& c : def.motions[mi].clips) {
            const Json& prev = old["sets"][key.c_str()][c.name.c_str()];
            if (prev.isObj() && prev.str("h", "") == hex64(c.hash)) s.set(c.name, prev);
        }
        for (auto& j : jobs) {
            if (j.motion != (int)mi || !j.done) continue;
            std::vector<u8> bytes;
            packPoseKeys(j.best.keys, bytes);
            Json e = Json::obj();
            e.set("h", hex64(j.fj.clip->hash)); e.set("f", hex64(j.finger));
            e.set("n", (int)j.best.keys.size()); e.set("seed", j.best.seed); e.set("score", (f64)((int)(j.best.total * 1000 + 0.5f)) / 1000.0);
            e.set("prompt", j.prompt);
            e.set("d", base64(bytes.data(), bytes.size()));
            s.set(j.clip, e);
        }
        if (s.size()) sets.set(key, s);
    }
    Json out = Json::obj();
    out.set("v", 1);
    out.set("note", "mooso forge 的輸出：Kimodo 生成、重定向到引擎骨架的全身動作（每格 138 位元組，base64）。h 是動作規格的雜湊，規格改了這一段就不會被使用，重跑 mooso forge 即可。");
    out.set("sets", sets);
    int done = 0;
    for (auto& j : jobs) done += j.done ? 1 : 0;
    if (done > 0 && !writeFile(forgePath, out.dump(1))) { printf("錯誤：寫不進 %s\n", forgePath.c_str()); return 1; }
    if (!keep) { std::string c2 = "rm -rf " + qWork; if (work.find("/forge-") != std::string::npos) (void)!system(c2.c_str()); }
    printf("完成：%d／%zu 段動作鍛造好了%s，寫在 %s（%.0f 秒）。\n", done, jobs.size(), failed ? "（有失敗的取樣，見上面）" : "", forgePath.c_str(), nowSec() - t0);
    printf("接下來：mooso motion %s <原型> <動作> out.png 看結果（加 --proc 看原本的程序化版本）；mooso run／export 會自動使用。\n", a.pos[0].c_str());
    return done == (int)jobs.size() && at == order.size() ? 0 : 1;
}
