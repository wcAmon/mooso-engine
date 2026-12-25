#include "egl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../engine/gfx/gl.h"

#include <dlfcn.h>

#include <initializer_list>

// EGL 與 GL 都在執行時才載入（dlopen），所以沒有顯示卡的機器也能執行這個程式、只是不能畫圖。
typedef void* EGLDisplay;
typedef void* EGLConfig;
typedef void* EGLSurface;
typedef void* EGLContext;
typedef void* EGLDeviceEXT;
typedef int EGLint;
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef void (*EGLFn)(void);
namespace {
EGLBoolean (*eglInitialize)(EGLDisplay, EGLint*, EGLint*);
EGLBoolean (*eglTerminate)(EGLDisplay);
EGLBoolean (*eglChooseConfig)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
EGLSurface (*eglCreatePbufferSurface)(EGLDisplay, EGLConfig, const EGLint*);
EGLContext (*eglCreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
EGLBoolean (*eglMakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
EGLBoolean (*eglDestroyContext)(EGLDisplay, EGLContext);
EGLBoolean (*eglDestroySurface)(EGLDisplay, EGLSurface);
EGLBoolean (*eglBindAPI)(EGLenum);
EGLFn (*eglGetProcAddress)(const char*);
EGLint (*eglGetError)(void);
const unsigned char* (*glGetString)(GLenum);
bool loadLibs(const char** what) {
    static bool done = false, ok = false;
    if (done) return ok;
    done = true;
    void* lib = nullptr;
    for (const char* n : {"libEGL.so.1", "libEGL.so"}) { lib = dlopen(n, RTLD_NOW | RTLD_GLOBAL); if (lib) break; }
    if (!lib) { *what = "libEGL.so.1"; return false; }
#define L(n) n = (decltype(n))dlsym(lib, #n); if (!n) { *what = #n; return false; }
    L(eglInitialize) L(eglTerminate) L(eglChooseConfig) L(eglCreatePbufferSurface) L(eglCreateContext) L(eglMakeCurrent)
    L(eglDestroyContext) L(eglDestroySurface) L(eglBindAPI) L(eglGetProcAddress) L(eglGetError)
#undef L
    if (!mo::glDynLoad(what)) return false;
    glGetString = (decltype(glGetString))mo::glDynSym("glGetString");
    if (!glGetString) { *what = "glGetString"; return false; }
    ok = true;
    return true;
}
}  // namespace

namespace mo {

namespace {
EGLDisplay g_dpy = nullptr;
EGLSurface g_surf = nullptr;
EGLContext g_ctx = nullptr;
GlCaps g_caps;
bool g_capsReady = false;

struct Opened { EGLDisplay d; EGLSurface s; EGLContext c; };
bool openOn(EGLDeviceEXT dev, Opened& o) {
    typedef EGLDisplay (*GetPD)(EGLenum, void*, const EGLint*);
    GetPD getPD = (GetPD)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!getPD) return false;
    o.d = getPD(0x313F /*EGL_PLATFORM_DEVICE_EXT*/, dev, nullptr);
    if (!o.d || !eglInitialize(o.d, nullptr, nullptr)) return false;
    const EGLint cfgAttr[] = {0x3033 /*SURFACE_TYPE*/, 0x0001 /*PBUFFER*/, 0x3040 /*RENDERABLE_TYPE*/, 0x0040 /*ES3*/, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(o.d, cfgAttr, &cfg, 1, &n) || n < 1) return false;
    eglBindAPI(0x30A0 /*EGL_OPENGL_ES_API*/);
    const EGLint pb[] = {0x3057 /*WIDTH*/, 16, 0x3056 /*HEIGHT*/, 16, 0x3038};
    o.s = eglCreatePbufferSurface(o.d, cfg, pb);
    const EGLint ctxAttr[] = {0x3098 /*CONTEXT_MAJOR*/, 3, 0x30FB /*MINOR*/, 0, 0x3038};
    o.c = eglCreateContext(o.d, cfg, nullptr, ctxAttr);
    if (!o.c || !eglMakeCurrent(o.d, o.s, o.s, o.c)) return false;
    return true;
}
void closeOn(Opened& o) {
    if (!o.d) return;
    eglMakeCurrent(o.d, nullptr, nullptr, nullptr);
    if (o.c) eglDestroyContext(o.d, o.c);
    if (o.s) eglDestroySurface(o.d, o.s);
    o = {};
}
}  // namespace

bool eglHeadlessInit(const char* gpuHint) {
    const char* what = "";
    if (!loadLibs(&what)) { fprintf(stderr, "這台機器不能畫圖：找不到 %s（需要 EGL 與 OpenGL ES 3 的驅動程式）。不需要畫面的指令不受影響。\n", what); return false; }
    setenv("EGL_LOG_LEVEL", "fatal", 0);
    const char* env = getenv("MOOSO_GPU");
    if (env && *env) gpuHint = env;
    typedef EGLBoolean (*QueryDevices)(EGLint, EGLDeviceEXT*, EGLint*);
    QueryDevices query = (QueryDevices)eglGetProcAddress("eglQueryDevicesEXT");
    if (!query) { fprintf(stderr, "mooso: 這個 EGL 沒有 eglQueryDevicesEXT\n"); return false; }
    EGLDeviceEXT devs[16];
    EGLint nd = 0;
    query(16, devs, &nd);
    int best = -1;
    long bestFree = -1;
    char names[16][128];
    for (int i = 0; i < nd; i++) {
        Opened o{};
        names[i][0] = 0;
        if (!openOn(devs[i], o)) { closeOn(o); continue; }
        const char* r = (const char*)glGetString(GL_RENDERER);
        snprintf(names[i], sizeof(names[i]), "%s", r ? r : "?");
        bool soft = strstr(names[i], "llvmpipe") || strstr(names[i], "SwiftShader") || strstr(names[i], "softpipe");
        GLint freeKb = 0;
        glGetIntegerv(0x9049 /*GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX*/, &freeKb);
        while (glGetError() != GL_NO_ERROR) {}
        long score = soft ? 0 : (freeKb > 0 ? freeKb : 1);
        if (gpuHint && *gpuHint) score = strstr(names[i], gpuHint) ? 1L << 40 : -1;
        if (score > bestFree) { bestFree = score; best = i; }
        closeOn(o);
    }
    if (best < 0) {
        fprintf(stderr, "mooso: 找不到可用的顯示卡（指定：%s）。看到的：\n", gpuHint && *gpuHint ? gpuHint : "無");
        for (int i = 0; i < nd; i++) fprintf(stderr, "  [%d] %s\n", i, names[i]);
        return false;
    }
    Opened o{};
    if (!openOn(devs[best], o)) return false;
    g_dpy = o.d; g_surf = o.s; g_ctx = o.c;
    snprintf(g_caps.renderer, sizeof(g_caps.renderer), "%s", names[best]);
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    g_caps.floatTargets = ext && (strstr(ext, "EXT_color_buffer_float") || strstr(ext, "EXT_color_buffer_half_float"));
    g_caps.floatLinear = ext && strstr(ext, "OES_texture_float_linear");
    g_caps.software = strstr(g_caps.renderer, "llvmpipe") || strstr(g_caps.renderer, "SwiftShader");
    glGetIntegerv(GL_MAX_SAMPLES, &g_caps.maxSamples);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &g_caps.maxTex);
    g_capsReady = true;
    return true;
}

void eglHeadlessShutdown() {
    Opened o{g_dpy, g_surf, g_ctx};
    closeOn(o);
    if (g_dpy) eglTerminate(g_dpy);
    g_dpy = nullptr; g_surf = nullptr; g_ctx = nullptr;
}

const char* eglRendererName() { return g_caps.renderer; }
const GlCaps& glCaps() { return g_caps; }

}  // namespace mo
