// mooso-engine 核心：型別、亂數、雜湊。這個檔與 math.h 不依賴任何函式庫，sim/ 可以在沒有 libc 的 wasm 裡用。
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mo {

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;
typedef float f32;
typedef double f64;

template <class T> constexpr T mmin(T a, T b) { return a < b ? a : b; }
template <class T> constexpr T mmax(T a, T b) { return a > b ? a : b; }
template <class T> constexpr T mclamp(T x, T lo, T hi) { return x < lo ? lo : x > hi ? hi : x; }
template <class T> constexpr void mswap(T& a, T& b) { T t = a; a = b; b = t; }

// 32 位元雜湊（整數 → 整數），程式化生成用它當「可重現的亂數」
constexpr u32 hash32(u32 x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return x;
}
constexpr u32 hash2(u32 a, u32 b) { return hash32(a * 0x9e3779b9U + hash32(b + 0x85ebca6bU)); }
constexpr u32 hash3(u32 a, u32 b, u32 c) { return hash2(hash2(a, b), c); }
constexpr u32 hashStr(const char* s, u32 h = 2166136261U) {
    while (*s) { h ^= (u8)*s++; h *= 16777619U; }
    return h;
}

// PCG32：同一個種子在原生與 wasm 產生一樣的數列
struct Rng {
    u64 s = 0x853c49e6748fea9bULL, inc = 0xda3e39cb94b95bdbULL;
    Rng() {}
    explicit Rng(u64 seed, u64 seq = 1) { s = 0; inc = (seq << 1) | 1; next(); s += seed; next(); }
    u32 next() {
        u64 o = s;
        s = o * 6364136223846793005ULL + inc;
        u32 x = (u32)(((o >> 18) ^ o) >> 27), r = (u32)(o >> 59);
        return (x >> r) | (x << ((32 - r) & 31));
    }
    f32 f() { return (next() >> 8) * (1.0f / 16777216.0f); }             // [0,1)
    f32 range(f32 a, f32 b) { return a + (b - a) * f(); }
    i32 irange(i32 a, i32 b) { return a + (i32)(next() % (u32)(b - a + 1)); }   // 含兩端
    bool chance(f32 p) { return f() < p; }
};

}  // namespace mo
