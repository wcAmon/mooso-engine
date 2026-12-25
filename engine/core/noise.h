// 噪聲函式庫：梯度噪聲、分形（fbm）、稜線、細胞（Worley）。全部由整數雜湊算出來，
// 不查表、不依賴平台的亂數，所以同一個種子在桌機和瀏覽器（wasm）算出來的形狀完全一樣。
// 用在：物件表面的起伏（岩石、樹皮）、顏色的髒污與苔痕、散佈的疏密。
#pragma once
#include "math.h"

namespace mo {

namespace nz {
inline u32 h3(i32 x, i32 y, i32 z, u32 seed) { return hash3((u32)x + seed * 0x9e3779b9U, (u32)y ^ (seed << 7), (u32)z + seed); }
inline f32 u01(u32 h) { return (h >> 8) * (1.0f / 16777216.0f); }
// 格點上的梯度和位移向量的內積（12 個方向，和 Perlin 的改良版相同）
inline f32 grad(u32 h, f32 x, f32 y, f32 z) {
    h &= 15;
    f32 u = h < 8 ? x : y, v = h < 4 ? y : (h == 12 || h == 14) ? x : z;
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}
inline f32 fade(f32 t) { return t * t * t * (t * (t * 6 - 15) + 10); }
}  // namespace nz

// 梯度噪聲，大約落在 [-1, 1]；格子大小是 1
inline f32 noise3(Vec3 p, u32 seed = 0) {
    f32 fx = mfloor(p.x), fy = mfloor(p.y), fz = mfloor(p.z);
    i32 X = (i32)fx, Y = (i32)fy, Z = (i32)fz;
    f32 x = p.x - fx, y = p.y - fy, z = p.z - fz;
    f32 u = nz::fade(x), v = nz::fade(y), w = nz::fade(z);
    auto g = [&](int i, int j, int k) { return nz::grad(nz::h3(X + i, Y + j, Z + k, seed), x - i, y - j, z - k); };
    f32 a = mlerp(mlerp(g(0, 0, 0), g(1, 0, 0), u), mlerp(g(0, 1, 0), g(1, 1, 0), u), v);
    f32 b = mlerp(mlerp(g(0, 0, 1), g(1, 0, 1), u), mlerp(g(0, 1, 1), g(1, 1, 1), u), v);
    return mlerp(a, b, w) * 0.97f;
}
// 分形噪聲：好幾層疊起來，每一層頻率乘 lacunarity、振幅乘 gain。結果大約在 [-1, 1]
inline f32 fbm3(Vec3 p, int octaves = 4, u32 seed = 0, f32 lacunarity = 2.0f, f32 gain = 0.5f) {
    f32 a = 1, sum = 0, tot = 0;
    for (int i = 0; i < octaves; i++) { sum += noise3(p, seed + (u32)i * 131) * a; tot += a; a *= gain; p = p * lacunarity; }
    return tot > 0 ? sum / tot : 0;
}
// 稜線噪聲：山脊、裂紋。結果在 [0, 1]，稜線上是 1
inline f32 ridged3(Vec3 p, int octaves = 4, u32 seed = 0, f32 lacunarity = 2.0f, f32 gain = 0.5f) {
    f32 a = 1, sum = 0, tot = 0;
    for (int i = 0; i < octaves; i++) { f32 n = 1 - mabs(noise3(p, seed + (u32)i * 131)); sum += n * n * a; tot += a; a *= gain; p = p * lacunarity; }
    return tot > 0 ? sum / tot : 0;
}
// 細胞噪聲：每個格子裡一個特徵點。f1、f2 是最近與第二近的距離，id 是最近那個點的雜湊（給每一塊不同的顏色或高度）。
// f2 - f1 在塊與塊的交界趨近 0：拿來做石板縫、龜裂、鱗片
struct Cell { f32 f1, f2; u32 id; };
inline Cell worley3(Vec3 p, u32 seed = 0) {
    i32 X = (i32)mfloor(p.x), Y = (i32)mfloor(p.y), Z = (i32)mfloor(p.z);
    Cell c{1e9f, 1e9f, 0};
    for (int k = -1; k <= 1; k++) for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
        u32 h = nz::h3(X + i, Y + j, Z + k, seed);
        Vec3 q((f32)(X + i) + nz::u01(h), (f32)(Y + j) + nz::u01(hash32(h + 1)), (f32)(Z + k) + nz::u01(hash32(h + 2)));
        f32 d = len2(q - p);
        if (d < c.f1) { c.f2 = c.f1; c.f1 = d; c.id = h; }
        else if (d < c.f2) c.f2 = d;
    }
    c.f1 = msqrt(c.f1); c.f2 = msqrt(c.f2);
    return c;
}

}  // namespace mo
