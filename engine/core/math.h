// 數學：向量、四元數、矩陣、包圍盒。座標：公尺、Y 朝上、右手系、-Z 是前方（和 glTF、three.js 一樣）。
// 三角函數是自己寫的多項式（誤差約 1e-6），不靠 libm：伺服器（原生）和瀏覽器（wasm）算出一樣的結果。
#pragma once
#include "base.h"

namespace mo {

constexpr f32 PI = 3.14159265358979f, TAU = 6.28318530717959f, DEG = PI / 180.0f;

inline f32 msqrt(f32 x) { return __builtin_sqrtf(x); }
inline f32 mabs(f32 x) { return __builtin_fabsf(x); }
inline f32 mfloor(f32 x) { return __builtin_floorf(x); }
inline f32 mceil(f32 x) { return __builtin_ceilf(x); }
inline f32 mround(f32 x) { return __builtin_floorf(x + 0.5f); }
inline f32 mfract(f32 x) { return x - mfloor(x); }
inline f32 msign(f32 x) { return x < 0 ? -1.0f : 1.0f; }
inline f32 mlerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }
inline f32 msat(f32 x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
inline f32 msmooth(f32 a, f32 b, f32 x) { f32 t = msat((x - a) / (b - a)); return t * t * (3 - 2 * t); }
inline f32 mmod(f32 x, f32 m) { return x - m * mfloor(x / m); }
inline f32 mwrapPi(f32 a) { return a - TAU * mfloor(a * (1.0f / TAU) + 0.5f); }   // 角度化到 [-π, π)

inline f32 msin(f32 x) {
    x -= TAU * mfloor(x * (1.0f / TAU) + 0.5f);
    if (x > PI * 0.5f) x = PI - x; else if (x < -PI * 0.5f) x = -PI - x;
    f32 a = x * x;
    return x * (1.0f + a * (-1.6666667e-1f + a * (8.3333333e-3f + a * (-1.9841270e-4f + a * (2.7557319e-6f + a * -2.5052108e-8f)))));
}
inline f32 mcos(f32 x) { return msin(x + PI * 0.5f); }
inline f32 mtan(f32 x) { return msin(x) / mcos(x); }
inline f32 matan(f32 x) {
    bool inv = mabs(x) > 1.0f;
    if (inv) x = 1.0f / x;
    f32 y = x / (1.0f + msqrt(1.0f + x * x));
    y = y / (1.0f + msqrt(1.0f + y * y));
    f32 a = y * y;
    f32 r = 4.0f * y * (1.0f + a * (-1.0f / 3 + a * (1.0f / 5 + a * (-1.0f / 7 + a * (1.0f / 9)))));
    return inv ? (x >= 0 ? PI * 0.5f : -PI * 0.5f) - r : r;
}
inline f32 matan2(f32 y, f32 x) {
    if (x > 0) return matan(y / x);
    if (x < 0) return matan(y / x) + (y >= 0 ? PI : -PI);
    return y > 0 ? PI * 0.5f : y < 0 ? -PI * 0.5f : 0.0f;
}
inline f32 macos(f32 x) { x = mclamp(x, -1.0f, 1.0f); return matan2(msqrt(1.0f - x * x), x); }
inline f32 masin(f32 x) { x = mclamp(x, -1.0f, 1.0f); return matan2(x, msqrt(1.0f - x * x)); }
inline f32 mexp(f32 x) {
    if (x < -87.0f) return 0.0f;
    if (x > 88.0f) x = 88.0f;
    f32 t = x * 1.44269504f, n = mfloor(t + 0.5f), f = (t - n) * 0.69314718f;
    f32 p = 1 + f * (1 + f * (0.5f + f * (1.0f / 6 + f * (1.0f / 24 + f * (1.0f / 120 + f * (1.0f / 720))))));
    union { u32 u; f32 v; } b;
    b.u = (u32)((i32)n + 127) << 23;
    return p * b.v;
}
inline f32 mlog(f32 x) {
    if (x <= 0) return -1e30f;
    union { f32 v; u32 u; } b;
    b.v = x;
    i32 e = (i32)((b.u >> 23) & 255) - 127;
    b.u = (b.u & 0x007fffffU) | 0x3f800000U;          // 尾數 [1,2)
    f32 m = b.v;
    if (m > 1.41421356f) { m *= 0.5f; e++; }
    f32 s = (m - 1) / (m + 1), a = s * s;
    return 2 * s * (1 + a * (1.0f / 3 + a * (1.0f / 5 + a * (1.0f / 7 + a * (1.0f / 9))))) + e * 0.69314718f;
}
inline f32 mpow(f32 a, f32 b) { return a <= 0 ? 0.0f : mexp(b * mlog(a)); }
// 與幀率無關的趨近：每秒剩下 e^-k
inline f32 mdamp(f32 a, f32 b, f32 k, f32 dt) { return b + (a - b) * mexp(-k * dt); }

struct Vec2 {
    f32 x = 0, y = 0;
    constexpr Vec2() {}
    constexpr Vec2(f32 x_, f32 y_) : x(x_), y(y_) {}
};
inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, f32 s) { return {a.x * s, a.y * s}; }
inline f32 dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline f32 len(Vec2 a) { return msqrt(dot(a, a)); }

struct Vec3 {
    f32 x = 0, y = 0, z = 0;
    constexpr Vec3() {}
    constexpr Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}
    constexpr explicit Vec3(f32 s) : x(s), y(s), z(s) {}
    f32& operator[](int i) { return (&x)[i]; }
    f32 operator[](int i) const { return (&x)[i]; }
    Vec3& operator+=(Vec3 b) { x += b.x; y += b.y; z += b.z; return *this; }
    Vec3& operator-=(Vec3 b) { x -= b.x; y -= b.y; z -= b.z; return *this; }
    Vec3& operator*=(f32 s) { x *= s; y *= s; z *= s; return *this; }
};
constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
constexpr Vec3 operator*(Vec3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(f32 s, Vec3 a) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr Vec3 operator/(Vec3 a, f32 s) { return {a.x / s, a.y / s, a.z / s}; }
constexpr f32 dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline f32 len(Vec3 a) { return msqrt(dot(a, a)); }
inline f32 len2(Vec3 a) { return dot(a, a); }
inline f32 dist(Vec3 a, Vec3 b) { return len(a - b); }
inline Vec3 norm(Vec3 a) { f32 l = len(a); return l > 1e-12f ? a * (1.0f / l) : Vec3(0, 1, 0); }
inline Vec3 lerp(Vec3 a, Vec3 b, f32 t) { return a + (b - a) * t; }
inline Vec3 vmin(Vec3 a, Vec3 b) { return {mmin(a.x, b.x), mmin(a.y, b.y), mmin(a.z, b.z)}; }
inline Vec3 vmax(Vec3 a, Vec3 b) { return {mmax(a.x, b.x), mmax(a.y, b.y), mmax(a.z, b.z)}; }
inline Vec3 vabs(Vec3 a) { return {mabs(a.x), mabs(a.y), mabs(a.z)}; }
// 任一條和 n 垂直的單位向量
inline Vec3 perp(Vec3 n) { return norm(mabs(n.y) < 0.9f ? cross(n, Vec3(0, 1, 0)) : cross(n, Vec3(1, 0, 0))); }

struct Vec4 {
    f32 x = 0, y = 0, z = 0, w = 0;
    constexpr Vec4() {}
    constexpr Vec4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(Vec3 v, f32 w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 xyz() const { return {x, y, z}; }
};

// 四元數 (x, y, z, w)
struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
    constexpr Quat() {}
    constexpr Quat(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
};
inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat conj(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
inline f32 dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline Quat norm(Quat q) {
    f32 l = msqrt(dot(q, q));
    if (l < 1e-12f) return Quat();
    f32 s = 1.0f / l;
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}
inline Vec3 rot(Quat q, Vec3 v) {
    Vec3 u(q.x, q.y, q.z), t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}
inline Quat qaxis(Vec3 axis, f32 ang) { f32 s = msin(ang * 0.5f); return {axis.x * s, axis.y * s, axis.z * s, mcos(ang * 0.5f)}; }
inline Quat qx(f32 a) { return {msin(a * 0.5f), 0, 0, mcos(a * 0.5f)}; }
inline Quat qy(f32 a) { return {0, msin(a * 0.5f), 0, mcos(a * 0.5f)}; }
inline Quat qz(f32 a) { return {0, 0, msin(a * 0.5f), mcos(a * 0.5f)}; }
// 先繞 Z（側傾）、再繞 X（俯仰）、最後繞 Y（偏航）
inline Quat qeuler(f32 pitch, f32 yaw, f32 roll) { return qy(yaw) * qx(pitch) * qz(roll); }
// 把方向 a 轉到 b 的最短旋轉
inline Quat qbetween(Vec3 a, Vec3 b) {
    a = norm(a); b = norm(b);
    f32 w = 1.0f + dot(a, b);
    if (w < 1e-6f) { Vec3 p = perp(a); return {p.x, p.y, p.z, 0}; }
    Vec3 c = cross(a, b);
    return norm(Quat(c.x, c.y, c.z, w));
}
inline Quat nlerp(Quat a, Quat b, f32 t) {
    f32 s = dot(a, b) < 0 ? -1.0f : 1.0f;
    return norm(Quat(a.x + (b.x * s - a.x) * t, a.y + (b.y * s - a.y) * t, a.z + (b.z * s - a.z) * t, a.w + (b.w * s - a.w) * t));
}
inline Quat slerp(Quat a, Quat b, f32 t) {
    f32 d = dot(a, b);
    if (d < 0) { b = {-b.x, -b.y, -b.z, -b.w}; d = -d; }
    if (d > 0.9995f) return nlerp(a, b, t);
    f32 th = macos(d), s = 1.0f / msin(th), wa = msin((1 - t) * th) * s, wb = msin(t * th) * s;
    return {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}
// 由三條正交軸（x 右、y 上、z 後）建四元數
inline Quat qbasis(Vec3 X, Vec3 Y, Vec3 Z) {
    f32 t = X.x + Y.y + Z.z;
    Quat q;
    if (t > 0) { f32 s = msqrt(t + 1) * 2; q = {(Y.z - Z.y) / s, (Z.x - X.z) / s, (X.y - Y.x) / s, 0.25f * s}; }
    else if (X.x > Y.y && X.x > Z.z) { f32 s = msqrt(1 + X.x - Y.y - Z.z) * 2; q = {0.25f * s, (Y.x + X.y) / s, (Z.x + X.z) / s, (Y.z - Z.y) / s}; }
    else if (Y.y > Z.z) { f32 s = msqrt(1 + Y.y - X.x - Z.z) * 2; q = {(Y.x + X.y) / s, 0.25f * s, (Z.y + Y.z) / s, (Z.x - X.z) / s}; }
    else { f32 s = msqrt(1 + Z.z - X.x - Y.y) * 2; q = {(Z.x + X.z) / s, (Z.y + Y.z) / s, 0.25f * s, (X.y - Y.x) / s}; }
    return norm(q);
}
// 面向 fwd（-Z 對準 fwd）、頭頂盡量朝 up
inline Quat qlook(Vec3 fwd, Vec3 up = Vec3(0, 1, 0)) {
    Vec3 z = norm(-fwd), x = cross(up, z);
    if (len2(x) < 1e-10f) x = perp(z);
    x = norm(x);
    return qbasis(x, cross(z, x), z);
}
// 繞 axis 的扭轉分量
inline Quat qtwist(Quat q, Vec3 axis) {
    f32 d = q.x * axis.x + q.y * axis.y + q.z * axis.z;
    Quat t(axis.x * d, axis.y * d, axis.z * d, q.w);
    return dot(t, t) < 1e-12f ? Quat() : norm(t);
}

// 剛體變換＋等比縮放（骨頭、實體都用它）
struct Xf {
    Vec3 p;
    Quat q;
    f32 s = 1;
    constexpr Xf() {}
    constexpr Xf(Vec3 p_, Quat q_ = Quat(), f32 s_ = 1) : p(p_), q(q_), s(s_) {}
    Vec3 pt(Vec3 v) const { return p + rot(q, v * s); }
    Vec3 dir(Vec3 v) const { return rot(q, v); }
};
inline Xf operator*(const Xf& a, const Xf& b) { return {a.pt(b.p), norm(a.q * b.q), a.s * b.s}; }
inline Xf inverse(const Xf& a) { Quat c = conj(a.q); f32 is = 1.0f / a.s; return {rot(c, a.p * -is), c, is}; }
inline Xf lerp(const Xf& a, const Xf& b, f32 t) { return {lerp(a.p, b.p, t), nlerp(a.q, b.q, t), mlerp(a.s, b.s, t)}; }

// 4×4，欄優先（和 OpenGL 一樣）：m[欄 * 4 + 列]
struct Mat4 {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    f32& at(int row, int col) { return m[col * 4 + row]; }
    f32 at(int row, int col) const { return m[col * 4 + row]; }
    Vec3 pt(Vec3 v) const {
        f32 w = m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15];
        return Vec3(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12], m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13], m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]) / w;
    }
    Vec3 dir(Vec3 v) const { return {m[0] * v.x + m[4] * v.y + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z, m[2] * v.x + m[6] * v.y + m[10] * v.z}; }
    Vec4 mul4(Vec4 v) const {
        return {m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w, m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
                m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w, m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w};
    }
    Vec3 pos() const { return {m[12], m[13], m[14]}; }
};
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 4; i++) r.m[c * 4 + i] = a.m[i] * b.m[c * 4] + a.m[4 + i] * b.m[c * 4 + 1] + a.m[8 + i] * b.m[c * 4 + 2] + a.m[12 + i] * b.m[c * 4 + 3];
    return r;
}
inline Mat4 mtranslate(Vec3 t) { Mat4 r; r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z; return r; }
inline Mat4 mscale(Vec3 s) { Mat4 r; r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z; return r; }
inline Mat4 mrot(Quat q) {
    Mat4 r;
    f32 x = q.x, y = q.y, z = q.z, w = q.w;
    r.m[0] = 1 - 2 * (y * y + z * z); r.m[1] = 2 * (x * y + z * w); r.m[2] = 2 * (x * z - y * w);
    r.m[4] = 2 * (x * y - z * w); r.m[5] = 1 - 2 * (x * x + z * z); r.m[6] = 2 * (y * z + x * w);
    r.m[8] = 2 * (x * z + y * w); r.m[9] = 2 * (y * z - x * w); r.m[10] = 1 - 2 * (x * x + y * y);
    return r;
}
inline Mat4 mtrs(Vec3 t, Quat q, Vec3 s) {
    Mat4 r = mrot(q);
    for (int i = 0; i < 3; i++) { r.m[i] *= s.x; r.m[4 + i] *= s.y; r.m[8 + i] *= s.z; }
    r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
    return r;
}
inline Mat4 mxf(const Xf& x) { return mtrs(x.p, x.q, Vec3(x.s)); }
inline Mat4 mrx(f32 a) { return mrot(qx(a)); }
inline Mat4 mry(f32 a) { return mrot(qy(a)); }
inline Mat4 mrz(f32 a) { return mrot(qz(a)); }
// 透視投影（深度 -1..1）。fovy 弧度
inline Mat4 mperspective(f32 fovy, f32 aspect, f32 zn, f32 zf) {
    Mat4 r;
    f32 f = 1.0f / mtan(fovy * 0.5f);
    r.m[0] = f / aspect; r.m[5] = f; r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf); r.m[15] = 0;
    return r;
}
inline Mat4 mortho(f32 l, f32 r_, f32 b, f32 t, f32 zn, f32 zf) {
    Mat4 r;
    r.m[0] = 2 / (r_ - l); r.m[5] = 2 / (t - b); r.m[10] = -2 / (zf - zn);
    r.m[12] = -(r_ + l) / (r_ - l); r.m[13] = -(t + b) / (t - b); r.m[14] = -(zf + zn) / (zf - zn);
    return r;
}
// 視圖矩陣：眼睛在 eye、看向 at
inline Mat4 mlookat(Vec3 eye, Vec3 at, Vec3 up = Vec3(0, 1, 0)) {
    Vec3 z = norm(eye - at), x = cross(up, z);
    if (len2(x) < 1e-10f) x = perp(z);
    x = norm(x);
    Vec3 y = cross(z, x);
    Mat4 r;
    r.m[0] = x.x; r.m[4] = x.y; r.m[8] = x.z; r.m[12] = -dot(x, eye);
    r.m[1] = y.x; r.m[5] = y.y; r.m[9] = y.z; r.m[13] = -dot(y, eye);
    r.m[2] = z.x; r.m[6] = z.y; r.m[10] = z.z; r.m[14] = -dot(z, eye);
    return r;
}
inline Mat4 minverse(const Mat4& a) {
    const f32* m = a.m;
    f32 inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    f32 det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Mat4 r;
    if (mabs(det) < 1e-30f) return r;
    det = 1.0f / det;
    for (int i = 0; i < 16; i++) r.m[i] = inv[i] * det;
    return r;
}

// 3×4 仿射（列優先三列），送進顯示卡的實例矩陣與骨頭矩陣
struct M34 {
    f32 m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    Vec3 pt(Vec3 v) const { return {m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3], m[4] * v.x + m[5] * v.y + m[6] * v.z + m[7], m[8] * v.x + m[9] * v.y + m[10] * v.z + m[11]}; }
};
inline M34 m34(const Mat4& a) {
    M34 r;
    for (int row = 0; row < 3; row++)
        for (int c = 0; c < 4; c++) r.m[row * 4 + c] = a.m[c * 4 + row];
    return r;
}
inline M34 m34(const Xf& x) { return m34(mxf(x)); }
inline M34 operator*(const M34& a, const M34& b) {
    M34 r;
    for (int i = 0; i < 3; i++) {
        const f32* ar = a.m + i * 4;
        for (int c = 0; c < 4; c++) r.m[i * 4 + c] = ar[0] * b.m[c] + ar[1] * b.m[4 + c] + ar[2] * b.m[8 + c] + (c == 3 ? ar[3] : 0);
    }
    return r;
}

struct Aabb {
    Vec3 lo = Vec3(1e30f), hi = Vec3(-1e30f);
    void add(Vec3 p) { lo = vmin(lo, p); hi = vmax(hi, p); }
    void add(const Aabb& b) { lo = vmin(lo, b.lo); hi = vmax(hi, b.hi); }
    Vec3 center() const { return (lo + hi) * 0.5f; }
    Vec3 half() const { return (hi - lo) * 0.5f; }
    bool valid() const { return lo.x <= hi.x; }
};

// 視錐：六個平面 (n, d)，n·p + d >= 0 在裡面
struct Frustum {
    Vec4 pl[6];
    void set(const Mat4& vp) {
        const f32* m = vp.m;
        auto row = [&](int r) { return Vec4(m[r], m[4 + r], m[8 + r], m[12 + r]); };
        Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
        auto mk = [](Vec4 a, Vec4 b, f32 s) { Vec4 p(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s, a.w + b.w * s); f32 l = msqrt(p.x * p.x + p.y * p.y + p.z * p.z); return Vec4(p.x / l, p.y / l, p.z / l, p.w / l); };
        pl[0] = mk(r3, r0, 1); pl[1] = mk(r3, r0, -1); pl[2] = mk(r3, r1, 1); pl[3] = mk(r3, r1, -1); pl[4] = mk(r3, r2, 1); pl[5] = mk(r3, r2, -1);
    }
    bool sphere(Vec3 c, f32 r) const {
        for (int i = 0; i < 6; i++) if (pl[i].x * c.x + pl[i].y * c.y + pl[i].z * c.z + pl[i].w < -r) return false;
        return true;
    }
    bool box(const Aabb& b) const {
        Vec3 c = b.center(), h = b.half();
        for (int i = 0; i < 6; i++) {
            f32 r = h.x * mabs(pl[i].x) + h.y * mabs(pl[i].y) + h.z * mabs(pl[i].z);
            if (pl[i].x * c.x + pl[i].y * c.y + pl[i].z * c.z + pl[i].w < -r) return false;
        }
        return true;
    }
};

// 顏色：頂點色存 sRGB 8 位元，光照用線性
inline f32 srgb2lin(f32 c) { return c <= 0.04045f ? c / 12.92f : mpow((c + 0.055f) / 1.055f, 2.4f); }
inline f32 lin2srgb(f32 c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * mpow(c, 1.0f / 2.4f) - 0.055f; }
struct Rgb8 { u8 r = 200, g = 200, b = 200; };
constexpr Rgb8 hexrgb(u32 h) { return {(u8)(h >> 16), (u8)(h >> 8), (u8)h}; }
inline Vec3 rgb2lin(Rgb8 c) { return {srgb2lin(c.r / 255.0f), srgb2lin(c.g / 255.0f), srgb2lin(c.b / 255.0f)}; }
inline Rgb8 mixrgb(Rgb8 a, Rgb8 b, f32 t) { return {(u8)(a.r + (b.r - a.r) * t), (u8)(a.g + (b.g - a.g) * t), (u8)(a.b + (b.b - a.b) * t)}; }

}  // namespace mo
