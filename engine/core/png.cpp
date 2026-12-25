#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mo {

u32 crc32(const u8* p, size_t n, u32 crc) {
    static u32 T[256];
    static bool init = false;
    if (!init) {
        for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320U ^ (c >> 1) : c >> 1; T[i] = c; }
        init = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; i++) crc = T[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

namespace {
struct BitW {
    std::vector<u8>& o;
    u32 acc = 0;
    int n = 0;
    void put(u32 v, int bits) { acc |= v << n; n += bits; while (n >= 8) { o.push_back((u8)acc); acc >>= 8; n -= 8; } }
    void huff(u32 code, int bits) { u32 r = 0; for (int i = 0; i < bits; i++) r |= ((code >> i) & 1) << (bits - 1 - i); put(r, bits); }   // 霍夫曼碼高位先送
    void flush() { if (n) { o.push_back((u8)acc); acc = 0; n = 0; } }
};
const u16 LEN_BASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const u8 LEN_EXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const u16 DIST_BASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const u8 DIST_EXTRA[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
void lit(BitW& b, int v) {
    if (v < 144) b.huff(0x30 + v, 8);
    else if (v < 256) b.huff(0x190 + v - 144, 9);
    else if (v < 280) b.huff(v - 256, 7);
    else b.huff(0xC0 + v - 280, 8);
}
}  // namespace

std::vector<u8> zlibCompress(const u8* d, size_t n) {
    std::vector<u8> out;
    out.reserve(n / 2 + 64);
    out.push_back(0x78); out.push_back(0x01);
    BitW b{out};
    b.put(1, 1); b.put(1, 2);          // 最後一塊、固定霍夫曼
    const int HB = 15, W = 32768;
    std::vector<i32> head(1 << HB, -1), prev(W, -1);
    auto h3 = [&](size_t i) { return ((u32)d[i] * 2654435761U ^ (u32)d[i + 1] * 40503U ^ (u32)d[i + 2] * 2246822519U) >> (32 - HB); };
    size_t i = 0;
    while (i < n) {
        int bl = 0, bd = 0;
        if (i + 2 < n) {
            u32 h = h3(i);
            i32 p = head[h];
            int chain = 24;
            while (p >= 0 && (i - (size_t)p) < (size_t)W && chain-- > 0) {
                int l = 0, mx = (int)mmin((size_t)258, n - i);
                while (l < mx && d[p + l] == d[i + l]) l++;
                if (l > bl) { bl = l; bd = (int)(i - p); if (l >= 258) break; }
                p = prev[p & (W - 1)];
            }
        }
        if (bl >= 4) {
            int lc = 28;
            while (LEN_BASE[lc] > bl) lc--;
            lit(b, 257 + lc);
            if (LEN_EXTRA[lc]) b.put(bl - LEN_BASE[lc], LEN_EXTRA[lc]);
            int dc = 29;
            while (DIST_BASE[dc] > bd) dc--;
            b.huff(dc, 5);
            if (DIST_EXTRA[dc]) b.put(bd - DIST_BASE[dc], DIST_EXTRA[dc]);
            for (int k = 0; k < bl; k++, i++)
                if (i + 2 < n) { u32 h = h3(i); prev[i & (W - 1)] = head[h]; head[h] = (i32)i; }
        } else {
            lit(b, d[i]);
            if (i + 2 < n) { u32 h = h3(i); prev[i & (W - 1)] = head[h]; head[h] = (i32)i; }
            i++;
        }
    }
    lit(b, 256);
    b.flush();
    u32 s1 = 1, s2 = 0;
    for (size_t k = 0; k < n; k++) { s1 = (s1 + d[k]) % 65521; s2 = (s2 + s1) % 65521; }
    u32 ad = (s2 << 16) | s1;
    for (int k = 3; k >= 0; k--) out.push_back((u8)(ad >> (k * 8)));
    return out;
}

std::vector<u8> encodePng(const u8* px, int w, int h, int ch) {
    size_t stride = (size_t)w * ch;
    std::vector<u8> raw((stride + 1) * h), tmp(stride);
    for (int y = 0; y < h; y++) {
        const u8* row = px + stride * y;
        const u8* up = y ? row - stride : nullptr;
        // 四種濾鏡挑絕對值總和最小的
        long best = -1;
        int bf = 0;
        for (int f : {0, 1, 2, 4}) {
            long sum = 0;
            for (size_t x = 0; x < stride; x++) {
                int a = x >= (size_t)ch ? row[x - ch] : 0, bb = up ? up[x] : 0, c = (up && x >= (size_t)ch) ? up[x - ch] : 0, v = row[x];
                int pr = 0;
                if (f == 1) pr = a;
                else if (f == 2) pr = bb;
                else if (f == 4) { int p = a + bb - c, pa = abs(p - a), pb = abs(p - bb), pc = abs(p - c); pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? bb : c); }
                u8 o = (u8)(v - pr);
                sum += o < 128 ? o : 256 - o;
            }
            if (best < 0 || sum < best) { best = sum; bf = f; }
        }
        u8* dst = raw.data() + (stride + 1) * y;
        dst[0] = (u8)bf;
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)ch ? row[x - ch] : 0, bb = up ? up[x] : 0, c = (up && x >= (size_t)ch) ? up[x - ch] : 0;
            int pr = 0;
            if (bf == 1) pr = a;
            else if (bf == 2) pr = bb;
            else if (bf == 4) { int p = a + bb - c, pa = abs(p - a), pb = abs(p - bb), pc = abs(p - c); pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? bb : c); }
            dst[1 + x] = (u8)(row[x] - pr);
        }
    }
    std::vector<u8> z = zlibCompress(raw.data(), raw.size()), out;
    static const u8 SIG[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    out.insert(out.end(), SIG, SIG + 8);
    auto chunk = [&](const char* type, const u8* data, size_t n) {
        for (int k = 3; k >= 0; k--) out.push_back((u8)(n >> (k * 8)));
        size_t at = out.size();
        out.insert(out.end(), type, type + 4);
        if (n) out.insert(out.end(), data, data + n);
        u32 c = crc32(out.data() + at, n + 4);
        for (int k = 3; k >= 0; k--) out.push_back((u8)(c >> (k * 8)));
    };
    u8 hd[13] = {(u8)(w >> 24), (u8)(w >> 16), (u8)(w >> 8), (u8)w, (u8)(h >> 24), (u8)(h >> 16), (u8)(h >> 8), (u8)h, 8, (u8)(ch == 4 ? 6 : 2), 0, 0, 0};
    chunk("IHDR", hd, 13);
    chunk("IDAT", z.data(), z.size());
    chunk("IEND", nullptr, 0);
    return out;
}

bool writePng(const std::string& path, const u8* px, int w, int h, int ch) {
    std::vector<u8> d = encodePng(px, w, h, ch);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(d.data(), 1, d.size(), f) == d.size();
    fclose(f);
    return ok;
}

}  // namespace mo
