// 著色器原始碼（GLSL ES 3.00）。全部集中在 shaders.cpp；註解一律英文或不寫：有些瀏覽器的編譯器遇到非 ASCII 註解會失敗。
#pragma once
namespace mo::glsl {
extern const char* COMMON;      // Frame UBO、雜訊、共用函式（頂點與片段都接在前面）
extern const char* VS_MESH;     // 靜態與蒙皮網格（實例化）
extern const char* FS_DEPTH;    // 只寫深度（陰影、預先深度）
extern const char* FS_LIT;      // 主要的光照
extern const char* VS_SCREEN;   // 全螢幕三角形
extern const char* FS_SKY;
extern const char* FS_POST;     // 合成：霧、泛光、曝光、色調映射
extern const char* FS_AO;       // 環境遮蔽＋螢幕空間的反射光收集
extern const char* FS_BLUR;     // 不跨邊緣的模糊
extern const char* FS_DOWN;     // 泛光：縮小
extern const char* FS_UP;       // 泛光：放大
extern const char* FS_SHAFT;    // 空氣中的光束
extern const char* FS_LUMA;     // 自動曝光：量平均亮度
extern const char* FS_HIST;     // 把這一格的畫面與深度縮小存起來（下一格的倒影用）
extern const char* FS_GI_LIGHT; // 探針：每條射線打到的點重新打光
extern const char* FS_GI_SUM;   // 探針：把射線加總成球諧
extern const char* VS_FX;       // 特效（公告板、光帶）
extern const char* FS_FX;
}  // namespace mo::glsl
