// 無頭顯示卡：不需要螢幕或視窗，直接在顯示卡上開一個 OpenGL ES 3 的 context（EGL device platform）。
#pragma once
namespace mo {
// gpuHint：顯示卡名稱的一部分（例如 "3060"）；空字串＝挑可用記憶體最多的那張。也可以用環境變數 MOOSO_GPU 指定。
bool eglHeadlessInit(const char* gpuHint = "");
void eglHeadlessShutdown();
const char* eglRendererName();
// GL 函式庫在執行時才載入（platform/native/gl_dyn.cpp）
bool glDynLoad(const char** missing);
void* glDynSym(const char* name);
}  // namespace mo
