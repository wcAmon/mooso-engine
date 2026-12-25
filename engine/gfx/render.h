// 繪圖引擎：GLES3／WebGL2。一格的流程：
//   太陽的層疊陰影 → 聚光燈陰影 → 燈光格 → 探針反射光 →（預先深度 → 環境遮蔽）→ HDR 主光照 → 特效 → 光束、泛光、自動曝光 → 色調映射
// 所有位置以「繪圖原點」為準（巨大世界由 world 模組搬動原點）；送進顯示卡前再換成相對鏡頭的座標，遠離原點也不會抖。
#pragma once
#include <vector>

#include "../core/math.h"
#include "../gen/mesh.h"
#include "gl.h"

namespace mo {

struct Env {
    Vec3 sunDir{0.45f, 0.75f, 0.48f};   // 指向太陽
    Vec3 sunColor{6.2f, 5.6f, 4.8f};
    f32 sunDisc = 0.99985f;
    Vec3 zenith{0.13f, 0.27f, 0.62f}, horizon{0.55f, 0.66f, 0.82f}, ground{0.26f, 0.23f, 0.19f};
    f32 skyIntensity = 1.0f, cloud = 0.42f, ambient = 1.0f;
    Vec3 fogColor{0.50f, 0.59f, 0.72f};
    f32 fogDensity = 0.0035f, fogFalloff = 0.06f, fogBase = 0, fogSun = 0.20f, fogMax = 0.92f;
    Vec2 wind{0.8f, 0.6f};
    f32 windStrength = 0.06f, windSpeed = 1;
    f32 exposure = 1.0f, autoKey = 0, saturation = 1.06f, contrast = 1.05f, vignette = 0.22f, bloom = 0.05f, shafts = 1.0f, sharpen = 0.15f, gi = 1.0f;
    Vec3 mountainColor{0.19f, 0.17f, 0.15f};     // 遠山（畫在天空上的三層稜線）的顏色
    f32 mountains = 0;                           // 遠山的高度：0＝沒有，1＝最高的稜線大約在地平線上 15 度
};
Env envLerp(const Env& a, const Env& b, f32 t);

struct Camera {
    Vec3 pos;
    Quat rot;
    f32 fovY = 60 * DEG, znear = 0.1f, zfar = 3000;
    Vec3 fwd() const { return mo::rot(rot, Vec3(0, 0, -1)); }
};

struct Light {
    Vec3 pos;
    f32 range = 10;
    Vec3 color{1, 1, 1};     // 亮度（點光源：距離 1 m 處的照度）
    f32 radius = 0.08f;      // 光源本身大小，避免貼近時爆亮
    Vec3 dir{0, -1, 0};
    f32 inner = 0, outer = 0;   // 聚光燈的半角（弧度）；outer=0 是點光源
    bool shadow = false;        // 只有聚光燈可以有影子，同時最多 4 盞
};

struct Inst {
    M34 xf;
    f32 tint[4] = {1, 1, 1, 1};   // a<1：用點陣淡出
    f32 pose = -1;                // addPose 回傳的值；-1 是不動的物件
    f32 seed = 0, flash = 0, glow = 0;   // glow：自己發光（顏色照材質）
};

struct Quality {
    int tier = 2;
    f32 scale = 1;
    int msaa = 4, shadowRes = 2048, cascades = 3, shadowFilter = 2;
    bool hdr = true, prepass = true, ao = true, bloom = true, shafts = true, gi = true;
    bool ssr = true;        // 螢幕空間的倒影（光滑的地板、水面、金屬映出畫面上的東西）
    f32 detailDist = 40, shadowDist = 120;
    int giBudget = 6000;
};
Quality qualityTier(int tier);   // 0 省電（手機）… 3 最高

// 探針反射光要問「這條線打到什麼」。world 模組實作（碰撞世界就是反射光世界）。
struct GiTracer {
    struct Hit { f32 t = -1; Vec3 n; Rgb8 albedo; f32 emissive = 0; bool inside = false, sunlit = true; };
    virtual ~GiTracer() {}
    virtual bool trace(Vec3 origin, Vec3 dir, f32 maxT, Vec3 sunDir, Hit& out) = 0;   // 沒打到回 false（看到天空）
};
struct GiConfig { int nx = 24, ny = 10, nz = 24, rays = 32; f32 spacing[2] = {2.0f, 8.0f}; f32 maxT[2] = {30, 110}; f32 bounce = 0.8f; };

typedef u32 MeshId;

struct Gfx {
    Quality q;
    GiConfig giCfg;
    GiTracer* tracer = nullptr;
    struct Stats { int draws = 0, tris = 0, insts = 0, lights = 0, giRays = 0, giPending = 0, glCalls = 0; } stats;

    bool init(int tier = 2);
    void setQuality(const Quality& nq);
    MeshId addMesh(const Mesh& m);
    void freeMesh(MeshId id);
    int meshTris(MeshId id) const;
    void setCastShadow(MeshId id, bool on);         // 關掉：這個模型不投影子（第一人稱手上的武器）
    void setShadowMesh(MeshId id, MeshId proxy);   // 畫影子時改用 proxy 的形狀（同一副骨架的低面數版本）

    void begin(const Camera& cam, const Env& env, int w, int h, f64 time, const f64* originWorld = nullptr);
    f32 addPose(const M34* bones, int n);
    void draw(MeshId id, const Inst& inst);
    void light(const Light& l);
    void fxSprite(Vec3 p, f32 size, Vec3 color, f32 alpha = 1, int shape = 0);      // shape：0 圓光點、2 圓環
    void fxGround(Vec3 p, f32 size, Vec3 color, f32 alpha = 1, int shape = 2);      // 平貼地面的光圈（範圍爆發）
    void fxBeam(Vec3 a, Vec3 b, f32 width, Vec3 color, f32 alpha = 1);              // 朝向鏡頭的光束（子彈軌跡）
    // 光帶，a[i]–b[i] 是第 i 節的兩端（a 那一側最亮），i=0 最新。kind 1：劍氣（寬的亮帶）；3：武器揮過的軌跡（只有邊緣一道亮線，後面很快淡掉）
    void fxRibbon(const Vec3* a, const Vec3* b, int n, Vec3 color, f32 alpha = 1, int kind = 1);
    void end(GLuint target = 0);
    void giInvalidate();       // 場景大改（區塊載入、門開關）後呼叫，探針會重新打線
    // 量每個階段花多久（會在階段之間等顯示卡做完，只在量測時打開）
    bool profile = false;
    struct ProfEntry { const char* name; f64 ms; int n; };
    std::vector<ProfEntry> prof;
    f64 profT = 0;
    void profAdd(const char* name, f64 ms);

    // ---- 內部 ----
    struct GMesh { GLuint vao = 0, vbo = 0, ibo = 0; int nIdx = 0; Vec3 c; f32 r = 0; bool skinned = false, used = false, twoSided = false, active = false; MeshId shadow = 0xffffffffu; bool noShadow = false; std::vector<Inst> inst; int vFirst = 0, vCount = 0, sFirst = 0, sCount[4] = {0, 0, 0, 0}, bound = -1; };
    struct Prog { GLuint id = 0; struct U { const char* n; GLint l; }; std::vector<U> u; GLint loc(const char* name); };
    struct Target { GLuint fbo = 0, tex = 0; int w = 0, h = 0; };
    struct GiCascade {
        GLuint texA = 0, texB = 0, hitA = 0, hitB = 0, fbo = 0;
        Target rad;
        std::vector<u8> a; std::vector<f32> b; std::vector<i32> held; std::vector<u8> state, rowDirty; std::vector<u32> queue; size_t qHead = 0;
        i32 gmin[3] = {0, 0, 0}; bool started = false; int dirty0 = 1 << 30, dirty1 = -1, wHit = 0, hHit = 0; u32 sweep = 0;
    };
    std::vector<GMesh> meshes;
    std::vector<MeshId> active;
    std::vector<Light> lights;
    std::vector<f32> bones;
    struct FxV { f32 p[3]; f32 c[4]; f32 uv[3]; };
    std::vector<FxV> fx;
    Camera cam;
    Env env;
    int W = 1, H = 1, sw = 0, sh = 0;
    f64 time = 0, origin[3] = {0, 0, 0};
    u32 frame = 0;
    Prog pLit, pDepth, pSky, pPost, pAo, pBlur, pDown, pUp, pShaft, pLuma, pGiLight, pGiSum, pFx, pHist;
    GLuint uboFrame = 0, uboLights = 0, instVbo = 0, fxVao = 0, fxVbo = 0, emptyVao = 0;
    GLuint boneTex = 0; int boneRows = 0;
    GLuint shadowTex = 0, shadowFbo = 0, spotTex = 0, spotFbo = 0, gridTex = 0;
    int shadowRes = 0, shadowLayers = 0;
    GLuint msFbo = 0, msColor = 0, msDepth = 0, sceneFbo = 0, sceneTex = 0, depthTex = 0, ldrFbo = 0, ldrTex = 0, ldrDepth = 0;
    Target ao[2], bloomT[6], shaftT, lumaT, histT;
    Mat4 prevVP;                // 上一格的鏡頭（倒影要把這一格的位置投影回上一格的畫面）
    f64 prevCam[3] = {0, 0, 0};
    bool histValid = false;
    int nBloom = 0, builtMsaa = -1; bool builtHdr = false;
    GiCascade gi[2];
    Vec3 giSun{0, 1, 0};
    bool giReady = false, lumaInit = false;
    std::vector<u8> scratch;

    void buildPrograms();
    void ensureTargets();
    void ensureGi();
    void updateGi();
    void quad();
    void drawSet(GMesh& m, int first, int count);
    void drawMeshes(int pass, int cascade);
    struct SpotSet { MeshId mesh; int first, count; };
    std::vector<SpotSet> spotSets[4];
    int nSpot = 0;
    std::vector<f32> stage;
    int cullState = -1;
};

}  // namespace mo
