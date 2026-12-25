// mooso 需要顯示卡的指令：character、motion、shot、run。
// 全部不開視窗：在顯示卡上直接畫到一張圖，存成 PNG，讓 agent 自己看結果。
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <cmath>

#include "cli.h"
#include "../engine/app/game.h"
#include "../engine/core/png.h"
#include "../platform/native/egl.h"

using namespace mo;

namespace {
double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void parseSize(const Args& a, int& W, int& H) {
    std::string s = a.get("size", "");
    int w = 0, h = 0;
    if (sscanf(s.c_str(), "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64 && w <= 8192 && h <= 8192) { W = w; H = h; }
}
bool gpuUp(const Args& a) {
    if (eglHeadlessInit(a.get("gpu", "").c_str())) return true;
    printf("錯誤：開不了顯示卡。character、motion、shot、run 需要一張支援 OpenGL ES 3 的顯示卡（NVIDIA／AMD／Intel 都可以，不需要螢幕）。\n"
           "　　　不需要顯示卡的指令：check、bake、export、serve。\n");
    return false;
}
struct Target {                       // 畫到這張圖，再讀回來存檔
    GLuint fbo = 0, tex = 0; int W = 0, H = 0;
    void make(int w, int h) {
        W = w; H = h;
        glGenFramebuffers(1, &fbo); glGenTextures(1, &tex);
        glActiveTexture(GL_TEXTURE0 + 15); glBindTexture(GL_TEXTURE_2D, tex); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    }
    bool save(const std::string& path) {
        std::vector<u8> px((size_t)W * H * 4), flip((size_t)W * H * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        for (int y = 0; y < H; y++) memcpy(&flip[(size_t)y * W * 4], &px[(size_t)(H - 1 - y) * W * 4], (size_t)W * 4);
        size_t slash = path.rfind('/');
        if (slash != std::string::npos && slash > 0) mkdirs(path.substr(0, slash));
        return writePng(path.c_str(), flip.data(), W, H, 4);
    }
};
MeshId studioFloor(Gfx& g) {
    Mesher gm; gm.col(0x77736b).mat(K_STONE, 0.85f).slab({-40, -0.5f, -40}, {40, 0, 40});
    return g.addMesh(gm.out);
}
Env studioEnv() {
    Env env; env.sunDir = norm(Vec3(-0.5f, 0.8f, -0.6f)); env.fogDensity = 0.0004f; env.vignette = 0.1f;
    return env;
}
u16 buttons(const Json& j) {
    static const char* names[] = {"light", "heavy", "jump", "guard", "dodge", "sprint", "fire", "aim", "reload", "special", "use"};
    u16 m = 0;
    auto one = [&](const std::string& s) { for (int i = 0; i < 11; i++) if (s == names[i]) m |= (u16)(1 << i); };
    if (j.isStr()) one(j.str()); else for (size_t i = 0; i < j.size(); i++) one(j[i].str());
    return m;
}
}  // namespace

// ---------------------------------------------------------------- character
int cmdCharacter(const Args& a) {
    if (a.pos.size() < 3) {
        printf("用法：mooso character <game.json|人物規格.json> <人物名字> <out.png> [--view full|face] [--tier 0-3] [--size 2000x1000] [--obj out.obj [--lod mid|far]]\n"
               "  把一位人物畫成五個角度（正面、斜前、側面、背面、低面數版本），並印出三角形數與生成時間。\n"
               "  第一個參數如果是單獨一份人物規格（不是遊戲包），人物名字隨便填。\n");
        return 1;
    }
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    const Json* spec = &pack;
    if (pack.has("characters")) {
        spec = &pack["characters"][a.pos[1].c_str()];
        if (!spec->isObj()) {
            printf("錯誤：遊戲包裡沒有人物「%s」。有的人物：", a.pos[1].c_str());
            for (auto& k : pack["characters"].k) printf(" %s", k.c_str());
            printf("\n"); return 1;
        }
    }
    Character ch;
    double t0 = nowMs();
    if (!buildCharacter(*spec, ch, &err)) { printf("錯誤（人物）：%s\n", err.c_str()); return 1; }
    double buildMs = nowMs() - t0;
    if (a.has("obj")) {      // 把網格存成 OBJ（頂點帶顏色），不用顯示卡也能檢查形狀
        std::string path = a.get("obj", "");
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) { printf("錯誤：寫不進 %s\n", path.c_str()); return 1; }
        const Mesh& m = a.get("lod", "") == "far" ? ch.far : a.get("lod", "") == "mid" ? ch.lod : ch.mesh;
        for (auto& v : m.v) fprintf(f, "v %.5f %.5f %.5f %.3f %.3f %.3f\n", v.p.x, v.p.y, v.p.z, v.c.r / 255.0f, v.c.g / 255.0f, v.c.b / 255.0f);
        for (size_t i = 0; i + 2 < m.idx.size(); i += 3) fprintf(f, "f %u %u %u\n", m.idx[i] + 1, m.idx[i + 1] + 1, m.idx[i + 2] + 1);
        fclose(f);
        printf("網格：%s（%zu 個頂點、%zu 個三角形）\n", path.c_str(), m.v.size(), m.tris());
    }
    if (!gpuUp(a)) return 1;
    Gfx g; if (!g.init(a.geti("tier", 3))) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    int W = 2000, H = 1000; parseSize(a, W, H);
    Target tg; tg.make(W, H);
    MeshId id = g.addMesh(ch.mesh), idLod = g.addMesh(ch.lod), ground = studioFloor(g);
    Pose pose; poseRest(ch.sk, pose);
    M34 skin[B_COUNT]; poseSkin(ch.sk, pose, skin);
    bool face = a.get("view", "full") == "face";
    f32 hh = ch.sk.height;
    Camera cam; cam.fovY = 24 * DEG;
    cam.pos = {0, hh * 0.55f, -hh * 5.2f};
    cam.rot = qlook(norm(Vec3(0, hh * 0.52f, 0) - cam.pos));
    if (face) { cam.pos = {0, hh * 0.86f, -hh * 2.1f}; cam.rot = qlook(norm(Vec3(0, hh * 0.80f, 0) - cam.pos)); }
    Env env = studioEnv();
    for (int f = 0; f < 3; f++) {
        g.begin(cam, env, W, H, 0);
        Inst in; g.draw(ground, in);
        const f32 angs[5] = {0, 0.75f, 1.57f, 3.14f, -0.75f};
        for (int i = 0; i < 5; i++) {
            if (face && (i == 0 || i == 4)) continue;
            Inst c; c.xf = m34(mtranslate({(2 - i) * hh * (face ? 0.36f : 0.92f), 0, 0}) * mry(angs[i]));
            c.pose = g.addPose(skin, B_COUNT);
            g.draw(i == 4 ? idLod : id, c);
        }
        g.end(tg.fbo);
    }
    glFinish();
    if (!tg.save(a.pos[2])) { printf("錯誤：寫不進 %s\n", a.pos[2].c_str()); return 1; }
    printf("人物「%s」：身高 %.2f m，%zu 個三角形（中距離 %zu、遠距離 %zu），%zu 個頂點，生成 %.0f ms%s%s\n", a.pos[1].c_str(), ch.sk.height, ch.mesh.tris(), ch.lod.tris(), ch.far.tris(), ch.mesh.v.size(), buildMs,
           ch.weapon.empty() ? "" : "，右手 ", ch.weapon.c_str());
    printf("圖：%s（%s）\n", a.pos[2].c_str(), face ? "臉部特寫，由左到右：斜前、側面、背面" : "由左到右：正面、斜前、側面、背面、低面數版本");
    return glGetError() ? 1 : 0;
}

// ---------------------------------------------------------------- prop
int cmdProp(const Args& a) {
    if (a.pos.size() < 2) {
        printf("用法：mooso prop <規格.json | '{\"type\":\"rock\"}' | game.json> <out.png> [--index N] [--size 2000x900] [--tier 0-3] [--obj out.obj [--lod mid|far]]\n"
               "  把一個道具（武器或場景物件）畫成三個角度，右邊兩個是中距離、遠距離用的低面數版本；並印出三角形數、大小、生成時間。\n"
               "  第一個參數可以是一份道具規格的檔案、直接寫在命令列上的 JSON，或遊戲包（用 --index 選世界裡的第幾種道具；不給就列出全部）。\n"
               "  可用的種類：%s\n", propTypes());
        return 1;
    }
    Json spec; std::string err;
    const std::string& src = a.pos[0];
    if (!src.empty() && src[0] == '{') spec = Json::parse(src, &err);
    else {
        std::string text;
        if (!readFile(src, text)) { printf("錯誤：讀不到 %s\n", src.c_str()); return 1; }
        spec = Json::parse(text, &err);
        if (err.empty() && spec.has("world")) {
            Json pack;
            if (!loadPack(src, pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
            WorldRecipe rc;
            if (!rc.load(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
            if (!a.has("index")) {
                printf("這個世界有 %zu 種道具（用 --index N 選一種來畫）：\n", rc.props.size());
                for (size_t i = 0; i < rc.props.size(); i++) {
                    std::string d = rc.props[i].dump();
                    if (d.size() > 150) { size_t cut = 140; while (cut > 0 && ((unsigned char)d[cut] & 0xC0) == 0x80) cut--; d = d.substr(0, cut) + " …（共 " + std::to_string(d.size()) + " 位元組）"; }
                    printf("  %2zu  %s\n", i, d.c_str());
                }
                return 0;
            }
            int i = a.geti("index", 0);
            if (i < 0 || i >= (int)rc.props.size()) { printf("錯誤：--index 要在 0～%zu 之間\n", rc.props.size() - 1); return 1; }
            spec = rc.props[(size_t)i];
        }
    }
    if (!err.empty() || !spec.isObj()) { printf("錯誤：道具規格不是合法的 JSON 物件%s%s\n", err.empty() ? "" : "：", err.c_str()); return 1; }
    Mesh mesh, lod, far; PropInfo info;
    double t0 = nowMs();
    if (!buildProp(spec, mesh, &info, &err)) { printf("錯誤（道具）：%s\n", err.c_str()); return 1; }
    double buildMs = nowMs() - t0;
    propLod(spec, mesh, lod, &far);
    {   // 寫了卻沒被用到的欄位（多半是拼錯）
        std::vector<std::string> pw;
        lintProp(spec, pw);
        for (auto& w : pw) printf("注意：%s\n", w.c_str());
    }
    if (a.has("obj")) {
        std::string path = a.get("obj", "");
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) { printf("錯誤：寫不進 %s\n", path.c_str()); return 1; }
        const Mesh& m = a.get("lod", "") == "far" ? far : a.has("lod") ? lod : mesh;
        for (auto& v : m.v) fprintf(f, "v %.5f %.5f %.5f %.3f %.3f %.3f\n", v.p.x, v.p.y, v.p.z, v.c.r / 255.0f, v.c.g / 255.0f, v.c.b / 255.0f);
        for (size_t i = 0; i + 2 < m.idx.size(); i += 3) fprintf(f, "f %u %u %u\n", m.idx[i] + 1, m.idx[i + 1] + 1, m.idx[i + 2] + 1);
        fclose(f);
        printf("網格：%s（%zu 個頂點、%zu 個三角形）\n", path.c_str(), m.v.size(), m.tris());
    }
    if (!gpuUp(a)) return 1;
    Gfx g; if (!g.init(a.geti("tier", 3))) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    int W = 2000, H = 900; parseSize(a, W, H);
    Target tg; tg.make(W, H);
    MeshId id = g.addMesh(mesh), idLod = g.addMesh(lod), idFar = g.addMesh(far);
    Aabb b = mesh.bounds();
    Vec3 c = b.center(), hf = b.half();
    bool weapon = isWeapon(spec.str("type", ""));
    f32 lift = weapon ? -b.lo.y + 0.02f : 0;                       // 武器的握點在原點：整個抬到地面上
    f32 rad = mmax(msqrt(hf.x * hf.x + hf.z * hf.z), 0.05f), hh = mmax(hf.y * 2, 0.05f);
    f32 gap = rad * 2.25f;
    f32 aspect = (f32)W / H, tf = mtan(12 * DEG);
    f32 dist = mmax((gap * 2.5f + rad * 1.1f) / (tf * aspect), (hh * 0.62f + rad * 0.3f) / tf) * 1.06f;
    MeshId ground = studioFloor(g);
    Camera cam; cam.fovY = 24 * DEG; cam.znear = mmax(dist * 0.02f, 0.02f); cam.zfar = dist * 6 + 100;
    Vec3 look(0, c.y + lift, 0);
    cam.pos = {0, look.y + dist * 0.2f, -dist};
    cam.rot = qlook(norm(look - cam.pos));
    Env env = studioEnv();
    for (int f = 0, nf = mclamp(a.geti("frames", 3), 1, 600); f < nf; f++) {
        g.begin(cam, env, W, H, 0);
        Inst in; g.draw(ground, in);
        const f32 angs[5] = {0.5f, 2.2f, 3.9f, 0.5f, 0.5f};
        for (int i = 0; i < 5; i++) {
            Inst x; x.xf = m34(mtranslate({(2.0f - i) * gap, lift, 0}) * mry(angs[i]) * mtranslate({-c.x, 0, -c.z}));
            g.draw(i == 4 ? idFar : i == 3 ? idLod : id, x);
        }
        g.end(tg.fbo);
    }
    glFinish();
    if (!tg.save(a.pos[1])) { printf("錯誤：寫不進 %s\n", a.pos[1].c_str()); return 1; }
    printf("道具「%s」：%zu 個三角形（中距離 %zu、遠距離 %zu），%zu 個頂點，大小 %.2f × %.2f × %.2f m，生成 %.0f ms%s\n", spec.str("type", "").c_str(), mesh.tris(), lod.tris(), far.tris(), mesh.v.size(),
           hf.x * 2, hf.y * 2, hf.z * 2, buildMs, info.solid ? "" : "，不擋路");
    if (!weapon) printf("碰撞外框：(%.2f, %.2f, %.2f)～(%.2f, %.2f, %.2f)\n", info.box.lo.x, info.box.lo.y, info.box.lo.z, info.box.hi.x, info.box.hi.y, info.box.hi.z);
    else printf("握點到尖端 %.2f m%s\n", info.reach, info.twoHanded ? "，雙手" : "");
    printf("圖：%s（由左到右：三個角度、中距離版本、遠距離版本）\n", a.pos[1].c_str());
    return glGetError() ? 1 : 0;
}

// ---------------------------------------------------------------- motion
int cmdMotion(const Args& a) {
    if (a.pos.size() < 2) {
        printf("用法：mooso motion <game.json> <原型名字> [<動作名字> <out.png>] [--frames 8] [--yaw 30] [--spacing 1.0] [--size 2400x700] [--proc]\n"
               "  只給原型：列出這個原型的動作庫裡有哪些動作（長度、事件）。\n"
               "  給動作與輸出檔：把那一段動作畫成由左到右的連續格。\n");
        return 1;
    }
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    WorldRecipe recipe;
    if (!pack["world"].has("stream")) recipe.load(pack["world"], &err);
    GameDef def;
    if (!def.build(pack, &recipe, &err, true)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    int ai = -1;
    for (size_t i = 0; i < def.sim.arch.size(); i++) if (def.sim.arch[i].name == a.pos[1]) ai = (int)i;
    if (ai < 0) { printf("錯誤：沒有原型「%s」。有的原型：", a.pos[1].c_str()); for (auto& s : def.sim.arch) printf(" %s", s.name.c_str()); printf("\n"); return 1; }
    const MotionSet& ms = def.motions[def.arch[ai].motion];
    if (a.pos.size() < 4) {
        printf("原型「%s」（動作風格 %s）有 %zu 段動作：\n", a.pos[1].c_str(), def.sim.arch[ai].style.c_str(), ms.clips.size());
        for (auto& c : ms.clips) {
            f32 r[4]; c.rootAt(c.duration, r);
            printf("  %-14s %.2f 秒%s%s", c.name.c_str(), c.duration, c.loop ? "　循環" : "", c.forged() ? "　已鍛造" : "");
            if (!c.loop && (mabs(r[0]) > 0.02f || mabs(r[1]) > 0.02f)) printf("　前進 %.2f 個身高", r[0]);
            for (auto& e : c.events) printf("　%s@%.2f", e.name.c_str(), e.t);
            printf("\n");
        }
        return 0;
    }
    const Clip* clip = ms.find(a.pos[2]);
    if (!clip) { printf("錯誤：沒有動作「%s」。用 mooso motion %s %s 看有哪些。\n", a.pos[2].c_str(), a.pos[0].c_str(), a.pos[1].c_str()); return 1; }
    Character ch;
    const std::string& cname = def.sim.arch[ai].character;
    if (!buildCharacter(pack["characters"][cname.c_str()], ch, &err)) { printf("錯誤（人物 %s）：%s\n", cname.c_str(), err.c_str()); return 1; }
    if (!gpuUp(a)) return 1;
    Gfx g; if (!g.init(a.geti("tier", 2))) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    int W = 2400, H = 700; parseSize(a, W, H);
    Target tg; tg.make(W, H);
    MeshId id = g.addMesh(ch.mesh), ground = studioFloor(g);
    int n = mclamp(a.geti("frames", 8), 2, 24);
    f32 yaw = (f32)a.getf("yaw", 30) * DEG, spacing = (f32)a.getf("spacing", 1.0), hh = ch.sk.height;
    f32 width = n * spacing * hh;
    Camera cam; cam.fovY = 16 * DEG;
    f32 dist = width / (2 * mtan(8 * DEG) * (f32)W / H) * 1.04f;
    cam.pos = {0, hh * 0.75f, -dist};
    cam.rot = qlook(norm(Vec3(0, hh * 0.52f, 0) - cam.pos));
    Env env = studioEnv();
    for (int f = 0; f < 3; f++) {
        g.begin(cam, env, W, H, 0);
        Inst in; g.draw(ground, in);
        for (int i = 0; i < n; i++) {
            f32 t = clip->loop ? clip->duration * i / (f32)n : clip->duration * i / (f32)(n - 1);
            RigPose rp = clip->at(t);
            Pose pose;
            if (clip->forged() && !a.has("proc")) { clip->poseAt(ch.sk, t, pose); poseOffhand(ch.sk, rp, pose); }
            else rigSolve(ch.sk, rp, pose);
            M34 skin[B_COUNT]; poseSkin(ch.sk, pose, skin);
            // 根運動：前 = -Z，右 = +X
            Mat4 root = mtranslate({rp[RP_ROOT_SIDE] * hh, rp[RP_ROOT_UP] * hh, -rp[RP_ROOT_FWD] * hh}) * mry(-rp[RP_ROOT_YAW] * DEG);
            Inst c; c.xf = m34(mtranslate({((n - 1) * 0.5f - i) * hh * spacing, 0, 0}) * mry(yaw) * root);
            c.pose = g.addPose(skin, B_COUNT);
            g.draw(id, c);
        }
        g.end(tg.fbo);
    }
    glFinish();
    if (!tg.save(a.pos[3])) { printf("錯誤：寫不進 %s\n", a.pos[3].c_str()); return 1; }
    printf("動作「%s」：%.2f 秒%s，%zu 個事件%s；畫了 %d 格（由左到右是時間順序）→ %s\n", clip->name.c_str(), clip->duration, clip->loop ? "（循環）" : "", clip->events.size(),
           clip->forged() ? (a.has("proc") ? "，畫的是程序化的版本" : "，畫的是鍛造過的版本（--proc 看程序化的）") : "", n, a.pos[3].c_str());
    return glGetError() ? 1 : 0;
}

// ---------------------------------------------------------------- shot
int cmdShot(const Args& a) {
    if (a.pos.size() < 2) {
        printf("用法：mooso shot <game.json> <out.png> [--at x,z] [--above 1.7] [--yaw 0] [--pitch -5] [--top 半徑] [--roof] [--dark] [--tier 0-3] [--size 1600x900]\n"
               "  世界的截圖（沒有角色）。--at：站在哪（預設玩家出生點）；--yaw：0 朝 -Z、90 朝 +X。\n"
               "  --top：從正上方往下看這個半徑的範圍（圖的上方是 -Z、右方是 +X）。站的位置在建築裡時會把屋頂切掉，直接看到隔間；加 --roof 保留屋頂。\n"
               "         俯視圖預設換成均勻的天光（看格局用）；加 --dark 保留場景原本的光。\n");
        return 1;
    }
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    if (pack["world"].has("stream")) { printf("錯誤：請用原始的 game.json（這一份的世界要跟後端拿）。\n"); return 1; }
    WorldRecipe rc;
    if (!rc.load(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
    GameDef def;
    f64 cx = rc.spawn.x, cz = rc.spawn.z;
    if (def.build(pack, &rc, &err, false)) { cx = def.spawnX; cz = def.spawnZ; }
    if (a.has("at")) { double x = 0, z = 0; if (sscanf(a.get("at", "").c_str(), "%lf,%lf", &x, &z) != 2) { printf("錯誤：--at 要寫成 x,z\n"); return 1; } cx = x; cz = z; }
    if (!gpuUp(a)) return 1;
    int tier = a.geti("tier", 2);
    Gfx g; if (!g.init(tier)) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    World w; w.init(&g);
    if (!w.setRecipe(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
    g.tracer = &w;
    int W = 1600, H = 900; parseSize(a, W, H);
    Target tg; tg.make(W, H);
    bool top = a.has("top");
    f32 above = (f32)a.getf("above", 1.7), yaw = (f32)a.getf("yaw", 0) * DEG, pitch = (f32)a.getf("pitch", -5) * DEG;
    Camera cam; cam.fovY = 60 * DEG; cam.zfar = 6000;
    if (top) { f32 r = (f32)mmax(4.0, a.getf("top", 60)); cam.fovY = 76 * DEG; above = r / mtan(38 * DEG); pitch = -89.9f * DEG; }   // 不飛太高：太高的話地面會換成粗的版本、室內的燈也會被剔除
    double t0 = nowMs();
    f32 cy = w.recipe.height(cx, cz) + above;
    int it = 0;
    for (; it < 600; it++) { w.update(cx, top ? cy - above + 2 : cy, cz, 50); if (w.stats.pending == 0) break; }
    cy = w.height(cx, cz) + above;
    double readyMs = nowMs() - t0, acc = 0;
    cam.rot = qy(-yaw) * qx(pitch);
    bool cut = false;
    if (top && !a.has("roof")) { const Rooms* rm = w.recipe.roomsAt(cx, cz); if (rm && rm->roof) { f32 clipY = rm->floorY + rm->height - 0.35f; if (cy - clipY > 1) { cam.znear = cy - clipY; cut = true; } } }
    // 至少畫 40 格；反射光（GI）是分好幾格慢慢算完的，沒算完就多畫幾格再拍
    int frames = mclamp(a.geti("frames", 40), 2, 2000); int measured = 0;
    bool lit = top && !a.has("dark");
    for (int f = 0; f < frames; f++) {
        double t = nowMs();
        w.update(cx, top ? cy - above + 2 : cy, cz, 4);
        cam.pos = Vec3((f32)(cx - w.origin[0]), cy, (f32)(cz - w.origin[2]));
        Env env = w.env(cx, top ? cy - above + 2 : cy, cz, 0.016f);
        if (lit) {      // 俯視圖是給人看格局的：換成均勻的天光，不管原本是白天、夜晚還是停電
            env.zenith = env.horizon = Vec3(0.62f); env.ground = Vec3(0.4f); env.skyIntensity = 1; env.ambient = 1.25f; env.sunColor = Vec3(0);
            env.fogDensity = 0; env.shafts = 0; env.exposure = 1.5f; env.autoKey = 0; env.vignette = 0; env.bloom = 0; env.cloud = 0;
        }
        g.begin(cam, env, W, H, f * 0.016, w.origin);
        w.draw(cam, (f32)W / H);
        g.end(tg.fbo);
        glFinish();
        if (f >= 20) { acc += nowMs() - t; measured++; }
        if (f == frames - 1 && g.stats.giPending > 0 && frames < 400) frames += 20;
    }
    if (!tg.save(a.pos[1])) { printf("錯誤：寫不進 %s\n", a.pos[1].c_str()); return 1; }
    printf("世界截圖：站在 (%.1f, %.1f)，眼睛高度 %.1f m，%s → %s\n", cx, cz, cy, top ? (cut ? (lit ? "從上往下看（屋頂已切掉、均勻補光）" : "從上往下看（屋頂已切掉）") : (lit ? "從上往下看（均勻補光）" : "從上往下看")) : "平視", a.pos[1].c_str());
    printf("載入 %.0f ms；每格 %.2f ms（%dx%d，畫質 %d，%s）；節點 %d、道具 %d、燈 %d、三角形 %d\n", readyMs, acc / mmax(measured, 1), W, H, tier, eglRendererName(), w.stats.drawn, w.stats.inst, w.stats.lights, g.stats.tris);
    return glGetError() ? 1 : 0;
}

// ---------------------------------------------------------------- fly
int cmdFly(const Args& a) {
    if (a.pos.empty()) {
        printf("用法：mooso fly <game.json> [--from x,z] [--to x,z] [--speed 40] [--above 20] [--out 資料夾] [--shots 6] [--tier 0-3] [--size 1280x720]\n"
               "  用固定速度直線飛過世界，邊飛邊串流，量「大世界會不會破洞、會不會卡」：\n"
               "  每格時間、腳下的地面還沒載入的格數、同時在等的節點數；沿路存幾張截圖。預設從出生點飛到世界的另一頭。\n");
        return 1;
    }
    Json pack; std::string err;
    if (!loadPack(a.pos[0], pack, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    if (pack["world"].has("stream")) { printf("錯誤：請用原始的 game.json。\n"); return 1; }
    WorldRecipe rc;
    if (!rc.load(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
    double x0 = rc.spawn.x, z0 = rc.spawn.z, x1 = rc.extent * 0.82, z1 = rc.extent * 0.66;
    if (a.has("from") && sscanf(a.get("from", "").c_str(), "%lf,%lf", &x0, &z0) != 2) { printf("錯誤：--from 要寫成 x,z\n"); return 1; }
    if (a.has("to") && sscanf(a.get("to", "").c_str(), "%lf,%lf", &x1, &z1) != 2) { printf("錯誤：--to 要寫成 x,z\n"); return 1; }
    f32 speed = (f32)mclamp(a.getf("speed", 40), 1.0, 2000.0), above = (f32)a.getf("above", 20);
    double dist = std::sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
    if (dist < 1) { printf("錯誤：起點和終點太近\n"); return 1; }
    if (!gpuUp(a)) return 1;
    int tier = a.geti("tier", 2), W = 1280, H = 720; parseSize(a, W, H);
    Gfx g; if (!g.init(tier)) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    World w; w.init(&g);
    if (!w.setRecipe(pack["world"], &err)) { printf("錯誤（world）：%s\n", err.c_str()); return 1; }
    g.tracer = &w;
    Target tg; tg.make(W, H);
    double dx = (x1 - x0) / dist, dz = (z1 - z0) / dist;
    f32 yaw = matan2((f32)dx, -(f32)dz);
    Camera cam; cam.fovY = 62 * DEG; cam.zfar = 8000;
    cam.rot = qy(-yaw) * qx(-9 * DEG);
    f32 cy = w.recipe.height(x0, z0) + above;
    for (int i = 0; i < 600; i++) { w.update(x0, cy, z0, 50); if (w.stats.pending == 0) break; }
    const f32 dt = 1 / 60.0f;
    int frames = (int)(dist / speed / dt) + 1, shots = mclamp(a.geti("shots", 6), 0, 60), holes = 0, maxPending = 0, slow = 0, saved = 0, maxNodes = 0;
    double acc = 0, worst = 0;
    std::string out = a.get("out", "out");
    std::vector<std::string> files;
    for (int f = 0; f < frames; f++) {
        double x = x0 + dx * speed * dt * f, z = z0 + dz * speed * dt * f;
        f32 want = w.height(x, z) + above;
        cy += (want - cy) * mmin(1.0f, dt * 2.5f);
        double t = nowMs();
        bool ground = w.update(x, cy, z, 4);
        cam.pos = Vec3((f32)(x - w.origin[0]), cy, (f32)(z - w.origin[2]));
        Env env = w.env(x, cy, z, dt);
        g.begin(cam, env, W, H, f * dt, w.origin);
        w.draw(cam, (f32)W / H);
        g.end(tg.fbo);
        glFinish();
        double e = nowMs() - t;
        acc += e; worst = mmax(worst, e);
        if (e > 16.7) slow++;
        if (!ground) holes++;
        maxPending = mmax(maxPending, w.stats.pending); maxNodes = mmax(maxNodes, w.stats.nodes);
        if (shots && f == (int)((saved + 0.5) * frames / shots)) {
            char nm[32]; snprintf(nm, sizeof nm, "fly%02d.png", saved + 1); saved++;
            if (!tg.save(out + "/" + nm)) { printf("錯誤：寫不進 %s/%s\n", out.c_str(), nm); return 1; }
            files.push_back(out + "/" + nm);
        }
    }
    printf("飛越世界：(%.0f, %.0f) → (%.0f, %.0f)，%.1f 公里，時速 %.0f 公里（每秒 %.0f m），離地 %.0f m\n", x0, z0, x1, z1, dist / 1000, speed * 3.6f, speed, above);
    printf("共 %d 格：平均 %.2f ms、最慢 %.2f ms、超過 16.7 ms 的有 %d 格（%dx%d，畫質 %d，%s）\n", frames, acc / frames, worst, slow, W, H, tier, eglRendererName());
    printf("串流：腳下還沒有地面的格數 %d；同時最多等 %d 個節點；記憶體裡最多 %d 個節點\n", holes, maxPending, maxNodes);
    for (auto& s : files) printf("截圖：%s\n", s.c_str());
    printf(holes == 0 ? "沒有破洞。\n" : "有 %d 格飛到還沒載入的地方：速度太快，或把配方的 chunk 調大。\n", holes);
    return glGetError() ? 1 : 0;
}

// ---------------------------------------------------------------- run
int cmdRun(const Args& a) {
    if (a.pos.empty()) {
        printf("用法：mooso run <game.json> [--hero 名字] [--bot] [--seconds 30] [--script 腳本.json] [--out 資料夾] [--shots 4] [--tier 0-3] [--size 1280x720] [--fps 60] [--json]\n"
               "  不開視窗跑一場，印出結果與效能，並把截圖存到 --out。\n"
               "  --bot：自動操作（自己找敵人打），用來確認這個遊戲玩得通、贏得了。\n"
               "  --script：照腳本操作。腳本是一個陣列，每一步可以有：\n"
               "     \"for\": 秒數　\"move\": [右, 前]　\"look\": [轉幾度, 抬幾度]　\"press\"／\"hold\"／\"release\": 按鍵或按鍵陣列\n"
               "     \"shot\": \"檔名.png\"　\"say\": \"標籤\"（印出當時的狀態）　\"bot\": true/false\n"
               "     按鍵：light heavy jump guard dodge sprint fire aim reload special use\n");
        return 1;
    }
    Json packJ; std::string err, text, stext;
    if (!loadPack(a.pos[0], packJ, &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    Json script = Json::arr();
    if (a.has("script")) {
        if (!readFile(a.get("script", ""), stext)) { printf("錯誤：讀不到腳本 %s\n", a.get("script", "").c_str()); return 1; }
        script = Json::parse(stext, &err);
        if (!err.empty() || !script.isArr()) { printf("錯誤：腳本不是合法的 JSON 陣列：%s\n", err.c_str()); return 1; }
    } else {
        // 沒給腳本：自動操作 --seconds 秒，平均拍 --shots 張
        f32 secs = (f32)mclamp(a.getf("seconds", 30), 1.0, 3600.0); int shots = mclamp(a.geti("shots", 4), 0, 60);
        Json first = Json::obj(); first.set("bot", a.has("bot") || !a.has("idle")); first.set("for", 0.0); script.push(first);
        for (int i = 0; i < mmax(shots, 1); i++) {
            Json st = Json::obj(); st.set("for", (f64)secs / mmax(shots, 1));
            if (shots) { char nm[32]; snprintf(nm, sizeof nm, "run%02d.png", i + 1); st.set("shot", nm); }
            script.push(st);
        }
    }
    if (!gpuUp(a)) return 1;
    int tier = a.geti("tier", 2), W = 1280, H = 720; parseSize(a, W, H);
    Gfx g; if (!g.init(tier)) { printf("錯誤：繪圖初始化失敗\n"); return 1; }
    if (a.has("no-ssr")) { Quality qq = g.q; qq.ssr = false; g.setQuality(qq); }
    g.profile = a.has("profile");       // 量每個繪圖階段花多久（階段之間會等顯示卡做完，所以總時間會比平常長一點）
    Game game;
    double t0 = nowMs();
    if (!game.load(&g, packJ.dump(), &err)) { printf("錯誤：%s\n", err.c_str()); return 1; }
    double loadMs = nowMs() - t0;
    if (a.has("hero")) {              // --hero 名字或第幾位（從 1 算）
        std::string hn = a.get("hero", ""); int k = -1;
        for (size_t i = 0; i < game.def.heroes.size(); i++) if (game.def.sim.arch[game.def.heroes[i]].name == hn) k = (int)i;
        if (k < 0 && !hn.empty() && hn[0] >= '1' && hn[0] <= '9') k = atoi(hn.c_str()) - 1;
        if (k < 0 || k >= (int)game.def.heroes.size()) { printf("錯誤：沒有可以選的角色 %s\n", hn.c_str()); return 1; }
        game.setHero(k);
    }
    Target tg; tg.make(W, H);
    std::string out = a.get("out", "out");
    bool quiet = a.has("json");
    PadState pad; u16 held = 0;
    const f32 fps = (f32)mclamp(a.getf("fps", 60), 10.0, 1000.0), dt = 1 / fps;      // --fps：模擬不同的螢幕更新率（規則固定每秒 30 步，結果不該跟著變）
    double acc = 0, accSim = 0, accAnim = 0, worst = 0; int nf = 0, maxEnts = 0, maxDrawn = 0, maxTris = 0;
    for (int i = 0; i < 900 && !game.started; i++) game.frame(dt, pad, W, H, tg.fbo);
    if (!game.started) { printf("錯誤：世界一直沒有載入完成（出生點附近的節點算不出來？）\n"); return 1; }
    double startMs = nowMs() - t0;
    std::vector<std::string> saved;
    for (size_t si = 0; si < script.size(); si++) {
        const Json& st = script[si];
        if (st.has("move")) { pad.moveX = st["move"][0].f(); pad.moveY = st["move"][1].f(); }
        if (st.has("hold")) held |= buttons(st["hold"]);
        if (st.has("release")) held &= (u16)~buttons(st["release"]);
        if (st.has("bot")) game.bot = st["bot"].boolean();
        u16 pressed = st.has("press") ? buttons(st["press"]) : 0;
        f32 dur = st.f("for", 0);
        int n = mmax((int)(dur * fps + 0.5f), st.has("press") || st.has("shot") ? 1 : 0);
        f32 lx = st.has("look") ? st["look"][0].f() * DEG : 0, ly = st.has("look") ? st["look"][1].f() * DEG : 0;
        for (int f = 0; f < n; f++) {
            pad.held = f > 2 ? held : (u16)(held | pressed); pad.pressed = f == 0 ? pressed : 0;
            pad.lookX = lx / n; pad.lookY = ly / n;
            double t = nowMs();
            game.frame(dt, pad, W, H, tg.fbo);
            glFinish();
            double e = nowMs() - t;
            acc += e; accSim += game.stats.simMs; accAnim += game.stats.animMs; nf++; worst = mmax(worst, e);
            maxEnts = mmax(maxEnts, game.stats.ents); maxDrawn = mmax(maxDrawn, game.stats.drawn); maxTris = mmax(maxTris, g.stats.tris);
        }
        if (st.has("shot")) {
            std::string fn = st["shot"].str();
            if (fn.empty() || fn.find("..") != std::string::npos || fn[0] == '/') { printf("錯誤：腳本裡的 shot 檔名不合法：%s\n", fn.c_str()); return 1; }
            if (!tg.save(out + "/" + fn)) { printf("錯誤：寫不進 %s/%s\n", out.c_str(), fn.c_str()); return 1; }
            saved.push_back(out + "/" + fn);
        }
        if (st.has("say") && !quiet) {
            const Hud& h = game.hud;
            const Ent* p = game.sim.players.empty() || game.sim.players[0] < 0 ? nullptr : &game.sim.ents[game.sim.players[0]];
            printf("[%s] 時間 %.1f 秒　血 %.0f%%　擊破 %d　連擊 %d　場上敵人 %d　第 %d 波", st["say"].str().c_str(), h.time, h.hp * 100, h.kills, h.combo, h.alive, h.wave + 1);
            if (h.shooter) printf("　彈藥 %d/%d", h.ammo, h.mag);
            if (p) printf("　位置 (%.1f, %.1f, %.1f)　朝向 %.0f°", p->x, p->y, p->z, p->yaw / DEG);
            if (p && p->state == S_ATTACK && p->move >= 0) printf("　招式 %s（%.2f 秒）", game.sim.def->moves[p->move].name.c_str(), p->moveT);
            printf("\n");
        }
    }
    const Hud& h = game.hud;
    const char* result = h.state == 1 ? "win" : h.state == 2 ? "lose" : "running";
    unsigned glerr = glGetError();
    if (quiet) {
        Json j = Json::obj();
        j.set("result", result); j.set("kills", h.kills); j.set("time", (f64)h.time); j.set("hp", (f64)h.hp); j.set("alive", h.alive); j.set("wave", h.wave);
        j.set("frames", nf); j.set("avgMs", acc / mmax(nf, 1)); j.set("worstMs", worst); j.set("simMs", accSim / mmax(nf, 1)); j.set("animMs", accAnim / mmax(nf, 1));
        j.set("maxEntities", maxEnts); j.set("maxDrawn", maxDrawn); j.set("maxTriangles", maxTris); j.set("loadMs", loadMs); j.set("startMs", startMs); j.set("tier", tier); j.set("width", W); j.set("height", H);
        j.set("gpu", eglRendererName()); j.set("glError", (int)glerr);
        Json js = Json::arr(); for (auto& s : saved) js.push(s); j.set("shots", js);
        printf("%s\n", j.dump(1).c_str());
    } else {
        char goal[64] = "";
        if (h.objective == 0) snprintf(goal, sizeof goal, "／目標 %d", h.goal); else if (h.objective == 1) snprintf(goal, sizeof goal, "（目標：撐過 %.0f 秒）", h.timeLimit); else if (h.objective == 3) snprintf(goal, sizeof goal, "（沒有終點，看能擊破幾個）"); else snprintf(goal, sizeof goal, "（目標：全部打倒）");
        printf("結果：%s　擊破 %d%s　時間 %.1f 秒　血 %.0f%%　場上還有 %d 個敵人\n", h.state == 1 ? "勝利" : h.state == 2 ? "失敗" : "還在進行", h.kills, goal, h.time, h.hp * 100, h.alive);
        printf("效能：%d 格，平均 %.2f ms（最慢 %.2f ms）；規則 %.3f ms、動畫 %.3f ms；最多 %d 個角色（畫出 %d 個）、%d 個三角形\n", nf, acc / mmax(nf, 1), worst, accSim / mmax(nf, 1), accAnim / mmax(nf, 1), maxEnts, maxDrawn, maxTris);
        if (g.profile && !g.prof.empty()) {
            printf("繪圖各階段（每格平均，毫秒）：");
            for (auto& pe : g.prof) printf(" %s %.2f", pe.name, pe.ms / mmax(nf, 1));
            printf("\n");
        }
        printf("環境：%dx%d、畫質 %d、%s；載入 %.0f ms，開始前共 %.0f ms%s\n", W, H, tier, eglRendererName(), loadMs, startMs, glerr ? "　※ 有 OpenGL 錯誤" : "");
        for (auto& s : saved) printf("截圖：%s\n", s.c_str());
    }
    return glerr ? 1 : 0;
}
