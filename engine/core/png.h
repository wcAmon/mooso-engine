// PNG 輸出（無頭繪圖的截圖用）與 zlib 壓縮。自己寫的固定霍夫曼 deflate，不靠外部函式庫。
#pragma once
#include <string>
#include <vector>

#include "base.h"

namespace mo {
std::vector<u8> zlibCompress(const u8* data, size_t n);
std::vector<u8> encodePng(const u8* pixels, int w, int h, int channels);   // channels：3 或 4，第一列是影像的最上面
bool writePng(const std::string& path, const u8* pixels, int w, int h, int channels);
u32 crc32(const u8* p, size_t n, u32 crc = 0);
}  // namespace mo
