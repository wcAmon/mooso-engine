#include "recipe.h"

#include <string.h>

namespace mo {
namespace {

f32 hashf(i32 x, i32 z, u32 seed) { return (hash3((u32)x, (u32)z, seed) >> 8) * (1.0f / 16777216.0f); }
// 值雜訊（平滑內插），範圍 0–1
f32 vnoise(f64 x, f64 z, u32 seed) {
    f64 fx = x - (f64)(i64)x, fz = z - (f64)(i64)z;
    i32 ix = (i32)(i64)x, iz = (i32)(i64)z;
    if (fx < 0) { fx += 1; ix -= 1; }
    if (fz < 0) { fz += 1; iz -= 1; }
    f32 ux = (f32)(fx * fx * fx * (fx * (fx * 6 - 15) + 10)), uz = (f32)(fz * fz * fz * (fz * (fz * 6 - 15) + 10));
    f32 a = hashf(ix, iz, seed), b = hashf(ix + 1, iz, seed), c = hashf(ix, iz + 1, seed), d = hashf(ix + 1, iz + 1, seed);
    return mlerp(mlerp(a, b, ux), mlerp(c, d, ux), uz);
}
f32 fbm(f64 x, f64 z, u32 seed, int oct, f32 ridged) {
    f32 sum = 0, amp = 0.5f, norm = 0;
    for (int i = 0; i < oct; i++) {
        f32 n = vnoise(x, z, seed + (u32)i * 131u);
        f32 r = 1 - mabs(n * 2 - 1);                // 山脊
        sum += amp * mlerp(n, r * r, ridged);
        norm += amp;
        amp *= 0.5f; x = x * 2.03 + 17.1; z = z * 2.03 - 9.7;
    }
    return sum / norm;
}

void put16(std::vector<u8>& o, u32 v) { o.push_back((u8)v); o.push_back((u8)(v >> 8)); }
void put32(std::vector<u8>& o, u32 v) { put16(o, v & 0xffff); put16(o, v >> 16); }
void putf(std::vector<u8>& o, f32 v) { u32 u; memcpy(&u, &v, 4); put32(o, u); }
struct Rd {
    const u8* p; size_t n, at = 0; bool ok = true;
    u8 b() { if (at + 1 > n) { ok = false; return 0; } return p[at++]; }
    u32 u16_() { u32 a = b(); return a | (u32)b() << 8; }
    u32 u32_() { u32 a = u16_(); return a | u16_() << 16; }
    f32 f() { u32 u = u32_(); f32 v; memcpy(&v, &u, 4); return v; }
};
}  // namespace

// ---------- 編碼 ----------
// 節點資料要經網路傳、也要存成區域檔，所以先壓小：
//   1. 預測：高度、顏色、坡度都很平滑，存「和鄰居推算出來的值差多少」，數字大多接近 0；
//   2. 算術編碼：每一種資料各用一組會自己調整的機率（和 LZMA 的位元編碼器同一種），接近 0 的值只佔很少位元。
// 一塊草原節點大約從 13 KB 變成 3 KB。
namespace {
struct RcEnc {
    std::vector<u8>& o; u64 low = 0; u32 range = 0xffffffffu; u8 cache = 0; u64 cacheSize = 1;
    void shiftLow() {
        if ((u32)low < 0xff000000u || (low >> 32)) { u8 c = cache; do { o.push_back((u8)(c + (u8)(low >> 32))); c = 0xff; } while (--cacheSize); cache = (u8)((u32)low >> 24); }
        cacheSize++; low = (u64)((u32)low << 8);
    }
    void bit(u16& p, int b) {
        u32 bound = (range >> 11) * p;
        if (!b) { range = bound; p = (u16)(p + ((2048 - p) >> 5)); } else { low += bound; range -= bound; p = (u16)(p - (p >> 5)); }
        while (range < (1u << 24)) { range <<= 8; shiftLow(); }
    }
    void byte(u16* tree, u8 v) { u32 m = 1; for (int i = 7; i >= 0; i--) { int b = (v >> i) & 1; bit(tree[m], b); m = (m << 1) | (u32)b; } }
    void flush() { for (int i = 0; i < 5; i++) shiftLow(); }
};
struct RcDec {
    const u8* p; size_t n, at = 0; u32 range = 0xffffffffu, code = 0;
    u8 next() { return at < n ? p[at++] : 0; }
    void init() { for (int i = 0; i < 5; i++) code = code << 8 | next(); }
    int bit(u16& pr) {
        u32 bound = (range >> 11) * pr; int b;
        if (code < bound) { range = bound; pr = (u16)(pr + ((2048 - pr) >> 5)); b = 0; } else { code -= bound; range -= bound; pr = (u16)(pr - (pr >> 5)); b = 1; }
        while (range < (1u << 24)) { range <<= 8; code = code << 8 | next(); }
        return b;
    }
    u8 byte(u16* tree) { u32 m = 1; for (int i = 0; i < 8; i++) m = (m << 1) | (u32)bit(tree[m]); return (u8)m; }
};
enum { PL_HLO, PL_HHI, PL_R, PL_G, PL_B, PL_KIND, PL_SX, PL_SZ, PL_TAIL, PL_COUNT };
struct Probs { u16 t[PL_COUNT][256]; Probs() { for (auto& a : t) for (u16& v : a) v = 1024; } };
// 用左、上、左上三個鄰居推算：平面上的值剛好等於 左＋上－左上
template <class T> inline i32 predict(const T* a, int ix, int iz, int R, int stride, int ch) {
    size_t i = ((size_t)iz * R + ix) * stride + ch;
    if (ix > 0 && iz > 0) return (i32)a[i - stride] + (i32)a[i - (size_t)R * stride] - (i32)a[i - (size_t)R * stride - stride];
    if (ix > 0) return (i32)a[i - stride];
    if (iz > 0) return (i32)a[i - (size_t)R * stride];
    return 0;
}
}  // namespace

void encodeNode(const NodeData& n, std::vector<u8>& o) {
    o.clear();
    const int R = NODE_N + 1;
    // 後段：道具、方塊、燈（先排成位元組，再一起進編碼器）
    std::vector<u8> tail;
    f32 size = 1;
    for (auto& i : n.inst) while (size < mmax(i.x, i.z)) size *= 2;          // 道具的 x、z 以這個長度為 1 存成 16 位元
    put32(tail, (u32)n.inst.size());
    for (auto& i : n.inst) {
        put16(tail, i.prop); tail.push_back(i.cls); tail.push_back((u8)(i.yaw / (2 * PI) * 256));
        put16(tail, (u32)mclamp(i.x / size * 65535.0f + 0.5f, 0.0f, 65535.0f)); put16(tail, (u32)mclamp(i.z / size * 65535.0f + 0.5f, 0.0f, 65535.0f));
        putf(tail, i.y); put16(tail, (u32)mclamp(i.scale * 2048.0f + 0.5f, 0.0f, 65535.0f)); put32(tail, i.seed);
    }
    put32(tail, (u32)n.boxes.size());
    for (auto& b : n.boxes) { for (int k = 0; k < 3; k++) putf(tail, b.lo[k]); for (int k = 0; k < 3; k++) putf(tail, b.hi[k]); tail.push_back(b.color.r); tail.push_back(b.color.g); tail.push_back(b.color.b); tail.push_back(b.kind); tail.push_back(b.flags); putf(tail, b.emissive); }
    put32(tail, (u32)n.lights.size());
    for (auto& l : n.lights) { for (int k = 0; k < 3; k++) putf(tail, l.pos[k]); putf(tail, l.range); for (int k = 0; k < 3; k++) putf(tail, l.color[k]); for (int k = 0; k < 3; k++) putf(tail, l.dir[k]); putf(tail, l.inner); putf(tail, l.outer); }

    put32(o, 0x4e4f4f4d);                 // "MOON"
    o.push_back(2); o.push_back(n.level); put16(o, NODE_N);
    put32(o, (u32)n.nx); put32(o, (u32)n.nz);
    for (int i = 0; i < 8; i++) o.push_back(n.zoneW[i]);
    putf(o, size); put32(o, (u32)tail.size());
    Probs* pr = new Probs;
    RcEnc e{o};
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        i16 d = (i16)(n.h[(size_t)iz * R + ix] - predict(n.h.data(), ix, iz, R, 1, 0));
        u16 zz = (u16)((d << 1) ^ (d >> 15));
        e.byte(pr->t[PL_HLO], (u8)zz); e.byte(pr->t[PL_HHI], (u8)(zz >> 8));
    }
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        size_t i = ((size_t)iz * R + ix) * 4;
        for (int c = 0; c < 3; c++) { i8 d = (i8)(n.col[i + c] - predict(n.col.data(), ix, iz, R, 4, c)); e.byte(pr->t[PL_R + c], (u8)((d << 1) ^ (d >> 7))); }
        e.byte(pr->t[PL_KIND], (u8)(n.col[i + 3] ^ (ix > 0 ? n.col[i - 1] : iz > 0 ? n.col[i + 3 - (size_t)R * 4] : 0)));
    }
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        size_t i = ((size_t)iz * R + ix) * 2;
        for (int c = 0; c < 2; c++) { i8 d = (i8)(n.slope[i + c] - predict(n.slope.data(), ix, iz, R, 2, c)); e.byte(pr->t[PL_SX + c], (u8)((d << 1) ^ (d >> 7))); }
    }
    for (u8 b : tail) e.byte(pr->t[PL_TAIL], b);
    e.flush();
    delete pr;
}
bool decodeNode(const u8* data, size_t len, NodeData& n) {
    Rd r{data, len};
    if (r.u32_() != 0x4e4f4f4d || r.b() != 2) return false;
    n.level = r.b();
    if (r.u16_() != NODE_N) return false;
    n.nx = (i32)r.u32_(); n.nz = (i32)r.u32_();
    for (int i = 0; i < 8; i++) n.zoneW[i] = r.b();
    f32 size = r.f();
    u32 tailLen = r.u32_();
    if (!r.ok || tailLen > (64u << 20)) return false;
    const int R = NODE_N + 1;
    const size_t cnt = (size_t)R * R;
    n.h.assign(cnt, 0); n.col.assign(cnt * 4, 0); n.slope.assign(cnt * 2, 0);
    Probs* pr = new Probs;
    RcDec d{data + r.at, len - r.at};
    d.init();
    n.hmin = 1e9f; n.hmax = -1e9f;
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        u16 zz = d.byte(pr->t[PL_HLO]); zz = (u16)(zz | d.byte(pr->t[PL_HHI]) << 8);
        i16 dv = (i16)((zz >> 1) ^ (u16)(-(i16)(zz & 1)));
        i16 v = (i16)(predict(n.h.data(), ix, iz, R, 1, 0) + dv);
        n.h[(size_t)iz * R + ix] = v;
        f32 f = v * HEIGHT_UNIT; n.hmin = mmin(n.hmin, f); n.hmax = mmax(n.hmax, f);
    }
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        size_t i = ((size_t)iz * R + ix) * 4;
        for (int c = 0; c < 3; c++) { u8 zz = d.byte(pr->t[PL_R + c]); i8 dv = (i8)((zz >> 1) ^ (u8)(-(i8)(zz & 1))); n.col[i + c] = (u8)(predict(n.col.data(), ix, iz, R, 4, c) + dv); }
        n.col[i + 3] = (u8)(d.byte(pr->t[PL_KIND]) ^ (ix > 0 ? n.col[i - 1] : iz > 0 ? n.col[i + 3 - (size_t)R * 4] : 0));
    }
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        size_t i = ((size_t)iz * R + ix) * 2;
        for (int c = 0; c < 2; c++) { u8 zz = d.byte(pr->t[PL_SX + c]); i8 dv = (i8)((zz >> 1) ^ (u8)(-(i8)(zz & 1))); n.slope[i + c] = (i8)(predict(n.slope.data(), ix, iz, R, 2, c) + dv); }
    }
    std::vector<u8> tail(tailLen);
    for (u8& b : tail) b = d.byte(pr->t[PL_TAIL]);
    delete pr;
    if (d.at > d.n + 4) return false;          // 讀超過結尾：資料不完整
    Rd t{tail.data(), tail.size()};
    u32 ni = t.u32_(); if (ni > 200000) return false;
    n.inst.resize(ni);
    for (auto& i : n.inst) {
        i.prop = (u16)t.u16_(); i.cls = t.b(); i.yaw = t.b() * (2 * PI / 256);
        i.x = t.u16_() / 65535.0f * size; i.z = t.u16_() / 65535.0f * size; i.y = t.f(); i.scale = t.u16_() / 2048.0f; i.seed = t.u32_();
    }
    u32 nb = t.u32_(); if (nb > 200000) return false;
    n.boxes.resize(nb);
    for (auto& b : n.boxes) { for (int k = 0; k < 3; k++) b.lo[k] = t.f(); for (int k = 0; k < 3; k++) b.hi[k] = t.f(); b.color.r = t.b(); b.color.g = t.b(); b.color.b = t.b(); b.kind = t.b(); b.flags = t.b(); b.emissive = t.f(); }
    u32 nl = t.u32_(); if (nl > 10000) return false;
    n.lights.resize(nl);
    for (auto& l : n.lights) { for (int k = 0; k < 3; k++) l.pos[k] = t.f(); l.range = t.f(); for (int k = 0; k < 3; k++) l.color[k] = t.f(); for (int k = 0; k < 3; k++) l.dir[k] = t.f(); l.inner = t.f(); l.outer = t.f(); }
    return t.ok;
}
std::string base64(const u8* d, size_t n) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o; o.reserve((n + 2) / 3 * 4);
    for (size_t i = 0; i < n; i += 3) {
        u32 v = (u32)d[i] << 16 | (i + 1 < n ? (u32)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        o += T[v >> 18]; o += T[(v >> 12) & 63]; o += i + 1 < n ? T[(v >> 6) & 63] : '='; o += i + 2 < n ? T[v & 63] : '=';
    }
    return o;
}
bool unbase64(const std::string& s, std::vector<u8>& out) {
    out.clear(); out.reserve(s.size() * 3 / 4);
    u32 v = 0; int bits = 0;
    for (char c : s) {
        int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (d < 0) { if (c == '=' || c == '\n' || c == '\r') continue; return false; }
        v = v << 6 | (u32)d; bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((u8)(v >> bits)); }
    }
    return true;
}

// ---------- 讀配方 ----------
namespace {
void envFrom(const Json& j, Env& e) {
    if (!j.isObj()) return;
    if (j.has("sunDir")) e.sunDir = norm(j["sunDir"].vec3(e.sunDir));
    if (j.has("sunAngle")) { f32 az = j["sunAngle"][0].f(40) * DEG, el = j["sunAngle"][1].f(50) * DEG; e.sunDir = Vec3(msin(az) * mcos(el), msin(el), mcos(az) * mcos(el)); }
    auto lin = [&](const char* k, Vec3& v, f32 mul) { if (j.has(k)) { if (j[k].isStr()) v = rgb2lin(j[k].color()) * mul; else v = j[k].vec3(v); } };
    lin("sunColor", e.sunColor, 6); lin("zenith", e.zenith, 1); lin("horizon", e.horizon, 1); lin("ground", e.ground, 1); lin("fogColor", e.fogColor, 1);
    if (j.has("sun")) e.sunColor = e.sunColor * (j["sun"].f(1) / mmax(mmax(e.sunColor.x, e.sunColor.y), mmax(e.sunColor.z, 1e-3f)));
    e.skyIntensity = j.f("sky", e.skyIntensity); e.cloud = j.f("cloud", e.cloud); e.ambient = j.f("ambient", e.ambient);
    e.fogDensity = j.f("fog", e.fogDensity); e.fogFalloff = j.f("fogFalloff", e.fogFalloff); e.fogBase = j.f("fogBase", e.fogBase); e.fogMax = j.f("fogMax", e.fogMax);
    e.exposure = j.f("exposure", e.exposure); e.autoKey = j.f("autoExposure", e.autoKey); e.saturation = j.f("saturation", e.saturation); e.contrast = j.f("contrast", e.contrast);
    e.vignette = j.f("vignette", e.vignette); e.bloom = j.f("bloom", e.bloom); e.shafts = j.f("shafts", e.shafts); e.gi = j.f("gi", e.gi);
    e.windStrength = j.f("wind", e.windStrength);
    e.mountains = mclamp(j.f("mountains", e.mountains), 0.0f, 3.0f); lin("mountainColor", e.mountainColor, 1);
}
Json envTo(const Env& e) {
    Json j = Json::obj();
    j.set("sunDir", Json::vec(e.sunDir)); j.set("sunColor", Json::vec(e.sunColor)); j.set("zenith", Json::vec(e.zenith)); j.set("horizon", Json::vec(e.horizon));
    j.set("ground", Json::vec(e.ground)); j.set("fogColor", Json::vec(e.fogColor));
    j.set("sky", e.skyIntensity); j.set("cloud", e.cloud); j.set("ambient", e.ambient); j.set("fog", e.fogDensity); j.set("fogFalloff", e.fogFalloff); j.set("fogBase", e.fogBase); j.set("fogMax", e.fogMax);
    j.set("exposure", e.exposure); j.set("autoExposure", e.autoKey); j.set("saturation", e.saturation); j.set("contrast", e.contrast); j.set("vignette", e.vignette); j.set("bloom", e.bloom); j.set("shafts", e.shafts); j.set("gi", e.gi); j.set("wind", e.windStrength);
    if (e.mountains > 0) { j.set("mountains", e.mountains); j.set("mountainColor", Json::vec(e.mountainColor)); }
    return j;
}
u8 clsFor(const std::string& type) {
    if (type == "tree" || type == "pine" || type == "tower" || type == "wall" || type == "tent" || type == "pillar") return 2;
    if (type == "rock" || type == "banner" || type == "machine" || type == "fence" || type == "lamp" || type == "model") return 1;
    return 0;
}
Json* field(Json& o, const char* key) { for (size_t i = 0; i < o.k.size(); i++) if (o.k[i] == key) return &o.a[i]; return nullptr; }
}  // namespace

Json WorldRecipe::resolveProp(const Json& spec, int depth) const {
    Json out = spec;
    std::string ty = spec.str("type", "");
    if (depth < 6 && models.isObj() && models[ty.c_str()].isObj()) {
        out = models[ty.c_str()];
        if (!out.has("type")) out.set("type", "model");
        for (size_t i = 0; i < spec.k.size(); i++) if (spec.k[i] != "type") out.set(spec.k[i], spec.a[i]);
        if (out.str("type", "") != ty) return resolveProp(out, depth + 1);      // 別名可以再指到別的名字；和自己同名（改內建種類的預設值）就到此為止
    }
    if (depth < 6 && out.str("type", "") == "model") if (Json* ps = field(out, "parts")) resolveParts(*ps, depth);
    return out;
}
void WorldRecipe::resolveParts(Json& parts, int depth) const {
    if (!parts.isArr()) return;
    for (Json& p : parts.a) {
        if (!p.isObj()) continue;
        if (Json* pr = field(p, "prop")) {
            Json spec = pr->isObj() ? *pr : Json::obj();
            if (pr->isStr()) spec.set("type", pr->str());
            if (pr->isObj() || pr->isStr()) *pr = resolveProp(spec, depth + 1);
        }
        if (Json* sub = field(p, "parts")) resolveParts(*sub, depth + 1);
        if (Json* mods = field(p, "mods")) {
            if (!mods->isArr()) continue;
            for (Json& md : mods->a) {
                if (!md.isObj() || md.k.empty() || md.k[0] != "scatter" || !md.a[0].isObj()) continue;
                Json one = Json::arr();
                one.push(md.a[0]);
                resolveParts(one, depth + 1);
                md.a[0] = one.a[0];
            }
        }
    }
}

int WorldRecipe::propIndex(const Json& spec0) {
    Json spec = resolveProp(spec0);
    std::string key = spec.dump();
    for (size_t i = 0; i < props.size(); i++) if (props[i].dump() == key) return (int)i;
    props.push_back(spec);
    return (int)props.size() - 1;
}

bool WorldRecipe::load(const Json& j, std::string* err) {
    *this = WorldRecipe();
    seed = (u32)j.i("seed", 1);
    chunk = j.f("chunk", 64);
    extent = j.f("extent", 2048);
    levels = j.i("levels", 5);
    const Json& t = j["terrain"];
    base = t.f("base", 0); amplitude = t.f("amplitude", 26); scale = t.f("scale", 340); ridged = t.f("ridged", 0.25f); warp = t.f("warp", 40); octaves = t.i("octaves", 5); edgeFall = t.f("edgeFall", 0);
    models = j["models"];
    const Json& zs = j["zones"];
    for (size_t i = 0; i < zs.size() && i < 8; i++) {
        const Json& z = zs[i];
        Zone q; q.name = z.str("name", "zone");
        envFrom(z["env"], q.env);
        q.ground = z.color("ground", q.ground); q.ground2 = z.color("ground2", q.ground); q.rock = z.color("rock", q.rock);
        if (kindByName(z.str("groundKind", "grass").c_str()) < 0) { if (err) *err = "分區「" + q.name + "」的 groundKind「" + z.str("groundKind", "") + "」不認得（可用：grass sand ground stone snow concrete tile wood …）"; return false; }
        q.groundKind = (u8)kindByName(z.str("groundKind", "grass").c_str());
        q.wet = (u8)(msat(z.f("wet", 0)) * 7 + 0.5f);
        q.amplitude = z.f("amplitude", 1); q.roughness = z.f("roughness", 1);
        const Json& sc = z["scatter"];
        for (size_t k = 0; k < sc.size(); k++) {
            const Json& s = sc[k];
            ScatterRule r;
            Json spec = s["prop"].isObj() ? s["prop"] : Json::obj();
            if (s["prop"].isStr()) spec.set("type", s["prop"].str());
            r.prop = (u16)propIndex(spec);
            // 同一種東西做幾個不同的種子，撒出來才不會每一棵都一樣（樹、石頭預設三種）
            std::string ty = props[r.prop].str("type", "");
            int nv = mclamp(s.i("variants", ty == "tree" || ty == "pine" || ty == "rock" ? 3 : 1), 1, 8);
            for (int v = 1; v < nv; v++) {
                Json sv = spec;
                sv.set("seed", spec.i("seed", 1) + v * 7);
                if (propIndex(sv) != r.prop + v) { nv = v; break; }       // 表裡已經有一樣的（編號接不起來）：就用到這裡
            }
            r.variants = (u8)nv;
            r.spacing = mclamp(s.f("spacing", 0.57f), 0.0f, 0.6f);
            r.cls = (u8)s.i("class", clsFor(ty));
            r.density = s.f("density", 0.002f); r.scaleMin = s["scale"][0].f(0.8f); r.scaleMax = s["scale"][1].f(1.25f);
            r.slopeMax = s.f("slopeMax", 0.6f); r.clump = s.f("clump", 0); r.hMin = s.f("above", -1e9f); r.hMax = s.f("below", 1e9f);
            r.onFlat = s.boolean("onFlat", false);
            q.scatter.push_back(r);
        }
        zones.push_back(q);
    }
    if (zones.empty()) zones.push_back(Zone());
    auto zoneByName = [&](const Json& v) { if (v.isNum()) return v.i(); for (size_t i = 0; i < zones.size(); i++) if (zones[i].name == v.str()) return (int)i; return 0; };
    const Json& rg = j["regions"];
    for (size_t i = 0; i < rg.size(); i++) { Region r; r.zone = zoneByName(rg[i]["zone"]); r.x = rg[i]["at"][0].num(); r.z = rg[i]["at"][1].num(); r.radius = rg[i].f("radius", 500); r.blend = rg[i].f("blend", 200); regions.push_back(r); }
    const Json& fl = j["flatten"];
    for (size_t i = 0; i < fl.size(); i++) {
        Flatten f; f.x = fl[i]["at"][0].num(); f.z = fl[i]["at"][1].num(); f.radius = fl[i].f("radius", 60); f.blend = fl[i].f("blend", 40);
        f.keepHeight = !fl[i].has("height"); f.height = fl[i].f("height", 0);
        flats.push_back(f);
    }
    const Json& st = j["structures"];
    for (size_t i = 0; i < st.size(); i++) {
        const Json& s = st[i];
        std::string type = s.str("type", "");
        f64 sx = s["at"][0].num(), sz = s["at"][1].num();
        if (type == "rooms") {
            Rooms r; r.x = sx; r.z = sz; r.cell = s.f("cell", 3); r.height = s.f("height", 3.2f); r.roof = s.boolean("roof", true);
            for (size_t k = 0; k < s["grid"].size(); k++) r.grid.push_back(s["grid"][k].str());
            r.d = (int)r.grid.size(); r.w = 0;
            for (auto& row : r.grid) r.w = mmax(r.w, (int)row.size());
            for (auto& row : r.grid) row.resize((size_t)r.w, ' ');
            if (s.boolean("center", true)) { r.x -= r.w * r.cell * 0.5f; r.z -= r.d * r.cell * 0.5f; }
            r.wall = s.color("wall", r.wall); r.floor = s.color("floor", r.floor); r.ceil = s.color("ceiling", r.ceil);
            if (kindByName(s.str("wallKind", "concrete").c_str()) < 0 || kindByName(s.str("floorKind", "tile").c_str()) < 0) { if (err) *err = "rooms 的 wallKind／floorKind「" + s.str("wallKind", "") + "／" + s.str("floorKind", "") + "」不認得（可用：concrete tile wood stone ground …）"; return false; }
            r.wallKind = (u8)kindByName(s.str("wallKind", "concrete").c_str()); r.floorKind = (u8)kindByName(s.str("floorKind", "tile").c_str());
            r.wet = (u8)(msat(s.f("wet", 0)) * 7 + 0.5f);
            if (s.has("lampColor")) r.lampColor = s["lampColor"].isStr() ? rgb2lin(s["lampColor"].color()) * s.f("lampPower", 60) : s["lampColor"].vec3(r.lampColor);
            r.lampRange = s.f("lampRange", 13);
            r.zone = s.has("zone") ? zoneByName(s["zone"]) : -1;
            Flatten f; f.x = r.x + r.w * r.cell * 0.5f; f.z = r.z + r.d * r.cell * 0.5f; f.hx = r.w * r.cell * 0.5f + 2; f.hz = r.d * r.cell * 0.5f + 2; f.blend = s.f("blend", 14); f.keepHeight = !s.has("floorY"); f.height = s.f("floorY", 0);
            flats.push_back(f);
            r.floorY = 0;                          // 之後用 height() 補
            rooms.push_back(r);
        } else if (type == "camp") {               // 營地：一圈木牆、門朝南、帳篷、旗子、火把、瞭望塔
            f32 rad = s.f("radius", 26);
            Flatten f; f.x = sx; f.z = sz; f.radius = rad + 6; f.blend = s.f("blend", 30); f.keepHeight = !s.has("floorY"); f.height = s.f("floorY", 0); flats.push_back(f);   // 沒指定高度：用這塊地中心原本的高度
            Json wall = Json::obj(); wall.set("type", "wall"); wall.set("length", 4.0); wall.set("height", s.f("wallHeight", 3.2f)); wall.set("style", s.str("wallStyle", "palisade"));
            int wi = propIndex(wall);
            int seg = (int)(2 * PI * rad / 4.0f);
            for (int k = 0; k < seg; k++) {
                f32 a = 2 * PI * k / seg;
                if (mabs(mwrapPi(a - PI)) < 0.22f) continue;     // 門
                Placed p; p.prop = (u16)wi; p.cls = 2; p.x = sx + msin(a) * rad; p.z = sz - mcos(a) * rad; p.yaw = -a; placed.push_back(p);
            }
            Json tent = Json::obj(); tent.set("type", "tent"); if (s.has("tentColor")) tent.set("color", s["tentColor"]);
            Json banner = Json::obj(); banner.set("type", "banner"); if (s.has("bannerColor")) banner.set("color", s["bannerColor"]);
            Json torch = Json::obj(); torch.set("type", "torch");
            Json tower = Json::obj(); tower.set("type", "tower");
            Json crate = Json::obj(); crate.set("type", "crate");
            int ti = propIndex(tent), bi = propIndex(banner), oi = propIndex(torch), wo = propIndex(tower), ci = propIndex(crate);
            int nt = s.i("tents", 5);
            for (int k = 0; k < nt; k++) { f32 a = 2 * PI * (k + 0.5f) / nt + 0.4f; Placed p; p.prop = (u16)ti; p.x = sx + msin(a) * rad * 0.58f; p.z = sz - mcos(a) * rad * 0.58f; p.yaw = -a + PI; placed.push_back(p); }
            for (int k = 0; k < 4; k++) { f32 a = PI * 0.5f * k + PI * 0.25f; Placed p; p.prop = (u16)wo; p.x = sx + msin(a) * (rad - 3); p.z = sz - mcos(a) * (rad - 3); p.yaw = -a; placed.push_back(p); }
            for (int k = 0; k < 8; k++) { f32 a = 2 * PI * k / 8 + 0.2f; Placed p; p.prop = (u16)(k % 2 ? bi : oi); p.cls = 1; p.x = sx + msin(a) * rad * 0.82f; p.z = sz - mcos(a) * rad * 0.82f; p.yaw = -a;
                if (!(k % 2)) { p.light = Vec3(7.5f, 4.2f, 1.6f); p.lightRange = 11; p.lightY = 1.9f; } placed.push_back(p); }
            for (int k = 0; k < 6; k++) { f32 a = hashf(k, 7, seed + (u32)i) * 2 * PI, rr = rad * (0.2f + 0.3f * hashf(k, 9, seed + (u32)i)); Placed p; p.prop = (u16)ci; p.cls = 0; p.x = sx + msin(a) * rr; p.z = sz - mcos(a) * rr; p.yaw = a * 3; placed.push_back(p); }
        } else if (type == "arena") {              // 戰場：方形的一圈木牆，四邊中間各開一個門，門邊有火把，牆邊插旗，四角有瞭望塔
            f32 half = s.f("half", 36), gate = mclamp(s.f("gate", 10), 0.0f, half * 2 - 8);
            Flatten f; f.x = sx; f.z = sz; f.radius = half * 1.42f + 6; f.blend = s.f("blend", 30); f.keepHeight = !s.has("floorY"); f.height = s.f("floorY", 0); flats.push_back(f);
            Json wall = Json::obj(); wall.set("type", "wall"); wall.set("length", 4.0); wall.set("height", s.f("wallHeight", 2.6f)); wall.set("style", s.str("wallStyle", "palisade"));
            Json banner = Json::obj(); banner.set("type", "banner"); if (s.has("bannerColor")) banner.set("color", s["bannerColor"]);
            Json torch = Json::obj(); torch.set("type", "torch"); torch.set("height", 1.9);
            Json tower = Json::obj(); tower.set("type", "tower");
            int wi = propIndex(wall), bi = propIndex(banner), oi = propIndex(torch), wo = propIndex(tower);
            int gi = -1;
            if (s.has("gateProp")) { Json g = s["gateProp"].isObj() ? s["gateProp"] : Json::obj(); if (s["gateProp"].isStr()) g.set("type", s["gateProp"].str()); gi = propIndex(g); }
            const bool torches = s.boolean("torches", true), banners = s.boolean("banners", true), towers = s.boolean("towers", true);
            const f32 run = half - gate * 0.5f;                         // 門邊到角落的那一段牆
            const int nseg = mmax(1, (int)mceil(run / 4.0f - 1e-3f));
            for (int k = 0; k < 4; k++) {
                const f32 a = PI * 0.5f * k, nx = msin(a), nz = -mcos(a), tx = mcos(a), tz = msin(a);     // n 朝外、t 沿著牆
                auto put = [&](int prop, f32 along, f32 inset, f32 yaw, u8 cls) -> Placed& {
                    Placed p; p.prop = (u16)prop; p.cls = cls; p.x = sx + nx * (half - inset) + tx * along; p.z = sz + nz * (half - inset) + tz * along; p.yaw = yaw; placed.push_back(p); return placed.back();
                };
                for (int side = -1; side <= 1; side += 2) {
                    for (int q = 0; q < nseg; q++) {                     // 牆一段 4 公尺；湊不滿整數段時，各段平均地互相疊一點
                        f32 c = gate * 0.5f + 2 + (nseg > 1 ? q * (run - 4) / (nseg - 1) : (run - 4) * 0.5f);
                        put(wi, side * c, 0, -a, 2);
                    }
                    if (torches) { Placed& t = put(oi, side * (gate * 0.5f + 1.2f), 1.6f, -a, 1); t.light = Vec3(7.5f, 4.2f, 1.6f); t.lightRange = 12; t.lightY = 2.2f; }
                    if (banners) { put(bi, side * (gate * 0.5f + run * 0.5f), 1.2f, -a + PI * 0.5f, 1); put(bi, side * (half - 2.2f), 2.2f, -a + PI * 0.5f, 1); }
                }
                if (gi >= 0) put(gi, 0, 0, -a, 2);
                if (towers) { Placed p; p.prop = (u16)wo; p.cls = 2; p.x = sx + (nx + tx) * (half + 3); p.z = sz + (nz + tz) * (half + 3); p.yaw = -a; placed.push_back(p); }
            }
        } else if (type == "prop" || s.has("prop")) {
            Json spec = s["prop"].isObj() ? s["prop"] : Json::obj();
            if (s["prop"].isStr()) spec.set("type", s["prop"].str());
            Placed p; p.prop = (u16)propIndex(spec); p.cls = (u8)s.i("class", clsFor(props[p.prop].str("type", ""))); p.x = sx; p.z = sz; p.yaw = s.f("yaw", 0) * DEG; p.scale = s.f("scale", 1); p.lift = s.f("lift", 0);
            if (s.has("light")) { p.light = s["light"].isStr() ? rgb2lin(s["light"].color()) * s.f("lightPower", 8) : s["light"].vec3(); p.lightRange = s.f("lightRange", 10); p.lightY = s.f("lightY", 2); }
            placed.push_back(p);
        } else { if (err) *err = "不認得的建築種類：" + type + "（可用：rooms、camp、arena、prop）"; return false; }
    }
    for (auto& r : rooms) r.floorY = height(r.x + r.w * r.cell * 0.5f, r.z + r.d * r.cell * 0.5f) + 0.02f;
    spawn = j["spawn"].vec3(Vec3(0, 0, 0));
    if (j["spawn"].size() == 2) spawn = Vec3(j["spawn"][0].f(), 0, j["spawn"][1].f());
    // 室內地圖上的 S：出生點
    for (auto& r : rooms) for (int iz = 0; iz < r.d; iz++) for (int ix = 0; ix < r.w; ix++) if (r.at(ix, iz) == 'S' && !j.has("spawn")) spawn = Vec3((f32)(r.x + (ix + 0.5f) * r.cell), 0, (f32)(r.z + (iz + 0.5f) * r.cell));
    for (auto& r : rooms) for (int iz = 0; iz < r.d; iz++) for (int ix = 0; ix < r.w; ix++) { char c = r.at(ix, iz); if (c >= '0' && c <= '9') markers.push_back({c, r.x + (ix + 0.5) * r.cell, r.z + (iz + 0.5) * r.cell}); }
    for (size_t i = 0; i < j["markers"].size(); i++) { const Json& m = j["markers"][i]; std::string n = m.str("name", "0"); markers.push_back({n.empty() ? '0' : n[0], m["at"][0].num(), m["at"][1].num()}); }
    return true;
}

Json WorldRecipe::header() const {
    Json j = Json::obj();
    j.set("chunk", chunk); j.set("extent", extent); j.set("levels", levels);
    Json ps = Json::arr(); for (auto& p : props) ps.push(p);
    j.set("props", ps);
    Json zs = Json::arr();
    for (auto& z : zones) { Json q = Json::obj(); q.set("name", z.name); q.set("env", envTo(z.env)); zs.push(q); }
    j.set("zones", zs);
    Json rs = Json::arr();
    for (auto& r : rooms) { Json q = Json::obj(); Json at = Json::arr(); at.push(r.x); at.push(r.z); q.set("at", at); q.set("w", r.w * r.cell); q.set("d", r.d * r.cell); q.set("h", r.height); q.set("zone", r.zone); q.set("floorY", r.floorY); rs.push(q); }
    j.set("interiors", rs);
    j.set("spawn", Json::vec(spawn));
    Json ms = Json::arr();
    for (auto& m : markers) { Json q = Json::arr(); q.push((int)m.c); q.push(m.x); q.push(m.z); ms.push(q); }
    j.set("markers", ms);
    return j;
}
bool WorldRecipe::loadHeader(const Json& j, std::string*) {
    *this = WorldRecipe();
    chunk = j.f("chunk", 64); extent = j.f("extent", 2048); levels = j.i("levels", 5);
    for (size_t i = 0; i < j["props"].size(); i++) props.push_back(j["props"][i]);
    for (size_t i = 0; i < j["zones"].size(); i++) { Zone z; z.name = j["zones"][i].str("name", ""); envFrom(j["zones"][i]["env"], z.env); zones.push_back(z); }
    if (zones.empty()) zones.push_back(Zone());
    for (size_t i = 0; i < j["interiors"].size(); i++) {
        const Json& q = j["interiors"][i]; Rooms r; r.x = q["at"][0].num(); r.z = q["at"][1].num(); r.cell = 1; r.w = (int)q.f("w", 0); r.d = (int)q.f("d", 0); r.height = q.f("h", 3); r.zone = q.i("zone", -1); r.floorY = q.f("floorY", 0);
        rooms.push_back(r);
    }
    spawn = j["spawn"].vec3();
    for (size_t i = 0; i < j["markers"].size(); i++) markers.push_back({(char)j["markers"][i][0].i(), j["markers"][i][1].num(), j["markers"][i][2].num()});
    return true;
}

// ---------- 地形 ----------
void WorldRecipe::zoneWeights(f64 x, f64 z, f32* w) const {
    for (int i = 0; i < 8; i++) w[i] = 0;
    f32 rest = 1;
    for (auto& r : regions) {
        f64 dx = x - r.x, dz = z - r.z;
        f32 d = (f32)msqrt((f32)(dx * dx + dz * dz));
        d += (vnoise(x / 90.0, z / 90.0, seed + 77) - 0.5f) * r.blend * 0.8f;       // 邊界不要太圓
        f32 k = 1 - msmooth(r.radius - r.blend, r.radius + r.blend, d);
        k = mmin(k, rest);
        w[r.zone] += k; rest -= k;
        if (rest <= 0) break;
    }
    w[0] += mmax(rest, 0.0f);
}
const Rooms* WorldRecipe::roomsAt(f64 x, f64 z) const {
    for (auto& r : rooms) if (x >= r.x && z >= r.z && x < r.x + r.w * r.cell && z < r.z + r.d * r.cell) return &r;
    return nullptr;
}
f32 WorldRecipe::height(f64 x, f64 z) const {
    f32 w[8];
    zoneWeights(x, z, w);
    f32 amp = 0, rough = 0;
    for (size_t i = 0; i < zones.size(); i++) { amp += w[i] * zones[i].amplitude; rough += w[i] * zones[i].roughness; }
    f64 wx = x + (vnoise(x / 210.0, z / 210.0, seed + 5) - 0.5f) * warp * 2, wz = z + (vnoise(x / 210.0 + 31.7, z / 210.0, seed + 6) - 0.5f) * warp * 2;
    f32 n = fbm(wx / scale, wz / scale, seed, octaves, ridged);
    f32 h = base + (n - 0.42f) * amplitude * 2 * amp;
    h += (vnoise(x / 9.0, z / 9.0, seed + 9) - 0.5f) * 0.5f * rough;
    if (edgeFall > 0) {
        f64 e = mmax(mabs((f32)x), mabs((f32)z));
        h -= msmooth((f32)extent - edgeFall, (f32)extent, (f32)e) * (amplitude + 20);
    }
    for (auto& f : flats) {
        f32 k;
        if (f.hx > 0) {
            f32 dx = mmax(mabs((f32)(x - f.x)) - f.hx, 0.0f), dz = mmax(mabs((f32)(z - f.z)) - f.hz, 0.0f);
            k = 1 - msmooth(0, f.blend, msqrt(dx * dx + dz * dz));
        } else {
            f64 dx = x - f.x, dz = z - f.z;
            k = 1 - msmooth(f.radius, f.radius + f.blend, (f32)msqrt((f32)(dx * dx + dz * dz)));
        }
        if (k <= 0) continue;
        f32 target = f.height;
        if (f.keepHeight) {           // 用這塊地中心原本的高度
            f32 w2[8]; zoneWeights(f.x, f.z, w2);
            f32 a2 = 0; for (size_t i = 0; i < zones.size(); i++) a2 += w2[i] * zones[i].amplitude;
            f64 cx = f.x + (vnoise(f.x / 210.0, f.z / 210.0, seed + 5) - 0.5f) * warp * 2, cz = f.z + (vnoise(f.x / 210.0 + 31.7, f.z / 210.0, seed + 6) - 0.5f) * warp * 2;
            target = base + (fbm(cx / scale, cz / scale, seed, octaves, ridged) - 0.42f) * amplitude * 2 * a2;
        }
        h = mlerp(h, target, k);
    }
    return h;
}

void WorldRecipe::generate(int level, i32 nx, i32 nz, NodeData& o) const {
    o = NodeData();
    o.level = (u8)level; o.nx = nx; o.nz = nz;
    const f64 size = nodeSize(level), ox = nx * size, oz = nz * size;
    const f32 cellSz = (f32)(size / NODE_N);
    const int R = NODE_N + 1;
    o.h.resize((size_t)R * R); o.col.resize((size_t)R * R * 4);
    o.hmin = 1e9f; o.hmax = -1e9f;
    // 多算外面一圈，坡度（法線）在節點邊界才會連續
    const int P = R + 2;
    std::vector<f32> hp((size_t)P * P);
    for (int iz = 0; iz < P; iz++) for (int ix = 0; ix < P; ix++) hp[(size_t)iz * P + ix] = height(ox + (ix - 1) * cellSz, oz + (iz - 1) * cellSz);
    o.slope.resize((size_t)R * R * 2);
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        f32 h = hp[(size_t)(iz + 1) * P + ix + 1];
        i32 q = (i32)mfloor(h / HEIGHT_UNIT + 0.5f);
        o.h[(size_t)iz * R + ix] = (i16)mclamp(q, -32767, 32767);
        o.hmin = mmin(o.hmin, h); o.hmax = mmax(o.hmax, h);
    }
    // 顏色：分區的地面色，陡的地方露出岩石
    for (int iz = 0; iz < R; iz++) for (int ix = 0; ix < R; ix++) {
        f64 x = ox + ix * cellSz, z = oz + iz * cellSz;
        f32 w[8]; zoneWeights(x, z, w);
        f32 sx = (hp[(size_t)(iz + 1) * P + ix + 2] - hp[(size_t)(iz + 1) * P + ix]) / (2 * cellSz), sz = (hp[(size_t)(iz + 2) * P + ix + 1] - hp[(size_t)iz * P + ix + 1]) / (2 * cellSz);
        o.slope[((size_t)iz * R + ix) * 2] = (i8)mclamp(sx * 32, -127.0f, 127.0f); o.slope[((size_t)iz * R + ix) * 2 + 1] = (i8)mclamp(sz * 32, -127.0f, 127.0f);
        f32 slope = msqrt(sx * sx + sz * sz);
        f32 n = vnoise(x / 23.0, z / 23.0, seed + 21), n2 = vnoise(x / 5.0, z / 5.0, seed + 22);
        Vec3 c(0); int best = 0;
        for (size_t i = 0; i < zones.size(); i++) {
            if (w[i] <= 0) continue;
            Rgb8 g = mixrgb(zones[i].ground, zones[i].ground2, msat(n * 1.4f - 0.2f + (n2 - 0.5f) * 0.7f));
            Rgb8 m = mixrgb(g, zones[i].rock, msmooth(0.55f, 0.95f, slope + n2 * 0.15f));
            c += Vec3(m.r, m.g, m.b) * w[i];
            if (w[i] > w[best]) best = (int)i;
        }
        u8 kind = slope + n2 * 0.15f > 0.78f ? (u8)K_STONE : zones[best].groundKind;
        const Rooms* rm = roomsAt(x, z);
        u8 wet = zones[best].wet;
        if (rm) { c = Vec3(rm->floor.r, rm->floor.g, rm->floor.b); kind = rm->floorKind; wet = rm->wet; }
        kind = (u8)((kind & 31) | (wet << 5));      // 材質種類只用到低 5 位元，高 3 位元放「濕的程度」
        u8* p = &o.col[((size_t)iz * R + ix) * 4];
        p[0] = (u8)mclamp(c.x, 0.0f, 255.0f); p[1] = (u8)mclamp(c.y, 0.0f, 255.0f); p[2] = (u8)mclamp(c.z, 0.0f, 255.0f); p[3] = kind;
    }
    { f32 w[8]; zoneWeights(ox + size * 0.5, oz + size * 0.5, w); for (int i = 0; i < 8; i++) o.zoneW[i] = (u8)(msat(w[i]) * 255 + 0.5f); }
    auto localH = [&](f64 x, f64 z) { return height(x, z); };
    // 撒東西：每條規則自己一張抖動格，格子大小由密度決定
    for (size_t zi = 0; zi < zones.size(); zi++) for (size_t ri = 0; ri < zones[zi].scatter.size(); ri++) {
        const ScatterRule& r = zones[zi].scatter[ri];
        if (r.cls < level) continue;
        // 太近的兩個只留一個（留雜湊值大的），所以不會有兩棵樹長在一起；這樣會少掉一些，格子先縮小補回來。
        // 0.7 個格子以內算太近時會留下 66.4%，格子縮成 √0.664 倍密度就不變；最小間距是平均間距的 0.57 倍。
        // 每個點只看隔壁八格，所以每個節點各算各的也接得起來（Poisson-disk 的效果，但不需要整張圖一起算）
        f64 cs0 = 1.0 / msqrt(mmax(r.density, 1e-6f));
        f64 k = mclamp(r.spacing / 0.57f, 0.0f, 1.05f) * 0.7;                // 幾個格子以內算太近
        f64 keepF = 1 - 0.686 * k * k;                                       // 存活率（模擬量出來的近似式：k=0.7 時 0.664）
        f64 cs = cs0 * msqrt((f32)keepF), rmin2 = (k * cs) * (k * cs);
        i64 x0 = (i64)mfloor((f32)(ox / cs)), x1 = (i64)mfloor((f32)((ox + size) / cs)), z0 = (i64)mfloor((f32)(oz / cs)), z1 = (i64)mfloor((f32)((oz + size) / cs));
        u32 rs = seed * 7919u + (u32)zi * 131u + (u32)ri * 17u;
        auto cand = [&](i64 ccx, i64 ccz, f64& px, f64& pz) { u32 h = hash3((u32)ccx, (u32)ccz, rs); px = (ccx + (h & 1023) / 1024.0) * cs; pz = (ccz + ((h >> 10) & 1023) / 1024.0) * cs; return h; };
        for (i64 cz = z0; cz <= z1; cz++) for (i64 cx = x0; cx <= x1; cx++) {
            f64 x, z;
            u32 hsh = cand(cx, cz, x, z);
            if (x < ox || x >= ox + size || z < oz || z >= oz + size) continue;
            if (k > 0) {
                u32 pri = hash32(hsh + 7);
                bool crowded = false;
                for (int dz = -1; dz <= 1 && !crowded; dz++) for (int dx = -1; dx <= 1; dx++) {
                    if (!dx && !dz) continue;
                    f64 qx, qz;
                    u32 hq = cand(cx + dx, cz + dz, qx, qz);
                    if ((qx - x) * (qx - x) + (qz - z) * (qz - z) < rmin2 && hash32(hq + 7) > pri) { crowded = true; break; }
                }
                if (crowded) continue;
            }
            f32 w[8]; zoneWeights(x, z, w);
            f32 keep = w[zi];
            if (r.clump > 0) keep *= msmooth(0.45f, 0.65f, vnoise(x / r.clump, z / r.clump, rs + 3));
            if ((hash32(hsh + 1) >> 8) * (1.0f / 16777216.0f) >= keep) continue;
            bool blocked = false;
            for (auto& f : flats) {
                if (f.hx > 0) { if (mabs((f32)(x - f.x)) < f.hx + 1 && mabs((f32)(z - f.z)) < f.hz + 1) blocked = true; }      // 室內：一律不長
                else if (!r.onFlat) { f64 dx = x - f.x, dz = z - f.z; if (dx * dx + dz * dz < (f64)(f.radius + 3) * (f.radius + 3)) blocked = true; }
            }
            if (blocked) continue;
            f32 h = localH(x, z);
            if (h < r.hMin || h > r.hMax) continue;
            f32 sx = (localH(x + 1.5, z) - h) / 1.5f, sz = (localH(x, z + 1.5) - h) / 1.5f;
            if (sx * sx + sz * sz > r.slopeMax * r.slopeMax) continue;
            u32 h2 = hash32(hsh + 2);
            NodeInst in; in.prop = (u16)(r.prop + (r.variants > 1 ? hash32(hsh + 5) % r.variants : 0)); in.cls = r.cls; in.x = (f32)(x - ox); in.z = (f32)(z - oz); in.y = h - 0.05f;
            in.yaw = (h2 & 255) * (2 * PI / 256); in.scale = mlerp(r.scaleMin, r.scaleMax, ((h2 >> 8) & 1023) / 1023.0f); in.seed = h2;
            o.inst.push_back(in);
        }
    }
    for (auto& p : placed) {
        if (p.cls < level || p.x < ox || p.x >= ox + size || p.z < oz || p.z >= oz + size) continue;
        NodeInst in; in.prop = p.prop; in.cls = p.cls; in.x = (f32)(p.x - ox); in.z = (f32)(p.z - oz); in.y = localH(p.x, p.z) + p.lift; in.yaw = p.yaw; in.scale = p.scale; in.seed = hash2((u32)(i32)p.x, (u32)(i32)p.z);
        o.inst.push_back(in);
        if (p.lightRange > 0 && level == 0) { NodeLight l; l.pos = Vec3(in.x, in.y + p.lightY, in.z); l.range = p.lightRange; l.color = p.light; o.lights.push_back(l); }
    }
    // 室內：牆是方塊，天花板是一片，燈、箱子、柱子、機器是道具
    for (auto& r : rooms) {
        if (level > 2) continue;
        f64 rx1 = r.x + r.w * r.cell, rz1 = r.z + r.d * r.cell;
        if (rx1 <= ox || r.x >= ox + size || rz1 <= oz || r.z >= oz + size) continue;
        f32 y0 = r.floorY, y1 = r.floorY + r.height;
        for (int iz = 0; iz < r.d; iz++) for (int ix = 0; ix < r.w; ix++) {
            char c = r.at(ix, iz);
            if (c == ' ') continue;
            f64 cx0 = r.x + ix * r.cell, cz0 = r.z + iz * r.cell, ccx = cx0 + r.cell * 0.5, ccz = cz0 + r.cell * 0.5;
            if (ccx < ox || ccx >= ox + size || ccz < oz || ccz >= oz + size) continue;      // 每一格只屬於一個節點
            Vec3 lo((f32)(cx0 - ox), y0, (f32)(cz0 - oz)), hi(lo.x + r.cell, y1, lo.z + r.cell);
            if (c == '#') {
                NodeBox b; b.lo = lo; b.hi = hi; b.hi.y = y1 + 0.25f; b.color = r.wall; b.kind = r.wallKind; b.flags = BOX_NOBOTTOM;
                // 往上疊一條腰線，牆面不會太單調
                o.boxes.push_back(b);
                continue;
            }
            if (c == 'W') {      // 窗：下半截牆＋發光的窗
                NodeBox b; b.lo = lo; b.hi = Vec3(hi.x, y0 + 1.0f, hi.z); b.color = r.wall; b.kind = r.wallKind; b.flags = BOX_NOBOTTOM; o.boxes.push_back(b);
                NodeBox t = b; t.lo.y = y0 + 2.3f; t.hi.y = y1 + 0.25f; t.flags = 0; o.boxes.push_back(t);
                NodeBox g; g.lo = Vec3(lo.x + r.cell * 0.42f, y0 + 1.0f, lo.z + r.cell * 0.42f); g.hi = Vec3(hi.x - r.cell * 0.42f, y0 + 2.3f, hi.z - r.cell * 0.42f);
                bool ns = r.at(ix - 1, iz) == '#' || r.at(ix + 1, iz) == '#';
                if (ns) { g.lo.x = lo.x; g.hi.x = hi.x; } else { g.lo.z = lo.z; g.hi.z = hi.z; }
                g.color = {170, 200, 215}; g.kind = K_GLASS; g.emissive = 0.6f; o.boxes.push_back(g);
                continue;
            }
            if (r.roof) { NodeBox b; b.lo = Vec3(lo.x, y1, lo.z); b.hi = Vec3(hi.x, y1 + 0.25f, hi.z); b.color = r.ceil; b.kind = K_CONCRETE; b.flags = BOX_CEILING | BOX_NOCOLLIDE; o.boxes.push_back(b); }
            if (c == 'D') {      // 門：上面有門楣
                NodeBox b; b.lo = Vec3(lo.x, y0 + 2.3f, lo.z); b.hi = Vec3(hi.x, y1, hi.z); b.color = r.wall; b.kind = r.wallKind; b.flags = BOX_NOCOLLIDE; o.boxes.push_back(b);
                bool ns = r.at(ix - 1, iz) == '#' && r.at(ix + 1, iz) == '#';   // 牆在左右：門洞沿 x 縮窄
                f32 jamb = r.cell * 0.2f;
                NodeBox a = b; a.flags = BOX_NOBOTTOM; a.lo.y = y0; a.hi.y = y0 + 2.3f;
                NodeBox a2 = a;
                if (ns) { a.hi.x = lo.x + jamb; a2.lo.x = hi.x - jamb; } else { a.hi.z = lo.z + jamb; a2.lo.z = hi.z - jamb; }
                o.boxes.push_back(a); o.boxes.push_back(a2);
            }
            auto place = [&](const char* type, u8 cls, f32 lift, const Json* extra) {
                Json spec = extra ? *extra : Json::obj(); spec.set("type", type);
                NodeInst in; in.prop = (u16)const_cast<WorldRecipe*>(this)->propIndex(spec); in.cls = cls; in.x = (f32)(ccx - ox); in.z = (f32)(ccz - oz); in.y = y0 + lift;
                in.seed = hash2((u32)ix + 1000u * (u32)iz, seed); in.yaw = ((in.seed >> 4) & 3) * (PI * 0.5f);
                o.inst.push_back(in);
            };
            if (c == 'L' || c == 'l') {
                if (level == 0) {
                    NodeLight l; l.pos = Vec3((f32)(ccx - ox), y1 - 0.35f, (f32)(ccz - oz)); l.range = r.lampRange; l.color = c == 'l' ? r.lampColor * 0.45f : r.lampColor;
                    l.dir = Vec3(0, -1, 0); l.inner = 1.2f; l.outer = 1.75f;      // 吸頂燈：往下照，但牆的上半截也照得到（邊緣略超過水平）
                    o.lights.push_back(l);
                }
                NodeBox b; b.lo = Vec3((f32)(ccx - ox) - 0.35f, y1 - 0.08f, (f32)(ccz - oz) - 0.35f); b.hi = Vec3((f32)(ccx - ox) + 0.35f, y1, (f32)(ccz - oz) + 0.35f);
                b.color = {255, 244, 220}; b.kind = K_GLOW; b.emissive = c == 'l' ? 2.0f : 5.0f; b.flags = BOX_NOCOLLIDE; o.boxes.push_back(b);
            }
            if (c == 'C') place("crate", 0, 0, nullptr);
            if (c == 'B') place("barrel", 0, 0, nullptr);
            if (c == 'M') place("machine", 1, 0, nullptr);
            if (c == 'P') { NodeBox b; f32 q = r.cell * 0.32f; b.lo = Vec3(lo.x + q, y0, lo.z + q); b.hi = Vec3(hi.x - q, y1, hi.z - q); b.color = r.wall; b.kind = r.wallKind; b.flags = BOX_NOBOTTOM | BOX_NOTOP; o.boxes.push_back(b); }
        }
    }
}

}  // namespace mo
