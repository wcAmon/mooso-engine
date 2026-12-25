#include "json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

namespace mo {

static thread_local JsonTrace* g_trace = nullptr;
JsonTrace::JsonTrace() { prev = g_trace; g_trace = this; }
JsonTrace::~JsonTrace() { g_trace = prev; }
void JsonTrace::note(const char* key) { if (keys.empty() || keys.back() != key) { keys.push_back(key); sorted = false; } }
bool JsonTrace::used(const std::string& key) {
    if (!sorted) { std::sort(keys.begin(), keys.end()); keys.erase(std::unique(keys.begin(), keys.end()), keys.end()); sorted = true; }
    return std::binary_search(keys.begin(), keys.end(), key);
}

const Json& Json::operator[](const char* key) const {
    static Json nul;
    if (g_trace) g_trace->note(key);
    if (type != Obj) return nul;
    for (size_t i = 0; i < k.size(); i++) if (k[i] == key) return a[i];
    return nul;
}
Json& Json::set(const std::string& key, const Json& v) {
    if (type != Obj) { type = Obj; a.clear(); k.clear(); }
    for (size_t i = 0; i < k.size(); i++) if (k[i] == key) { a[i] = v; return a[i]; }
    k.push_back(key);
    a.push_back(v);
    return a.back();
}
Rgb8 Json::color(Rgb8 d) const {
    if (type == Str && s.size() >= 7 && s[0] == '#') return hexrgb((u32)strtoul(s.c_str() + 1, nullptr, 16));
    if (type == Arr && a.size() >= 3) return {(u8)(msat(a[0].f()) * 255), (u8)(msat(a[1].f()) * 255), (u8)(msat(a[2].f()) * 255)};
    if (type == Num) return hexrgb((u32)n);
    return d;
}

namespace {
struct P {
    const char* p; const char* e; std::string err;
    void ws() {
        for (;;) {
            while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) p++;
            if (p + 1 < e && p[0] == '/' && p[1] == '/') { while (p < e && *p != '\n') p++; continue; }   // 允許 // 註解
            break;
        }
    }
    bool fail(const char* m) { if (err.empty()) { char b[96]; snprintf(b, sizeof b, "%s (位置 %ld)", m, (long)(p - (e - len))); err = b; } return false; }
    long len = 0;
    bool str(std::string& out) {
        p++;
        while (p < e && *p != '"') {
            if (*p == '\\' && p + 1 < e) {
                p++;
                switch (*p) {
                    case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break; case 'b': out += '\b'; break; case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= e) return fail("\\u 不完整");
                        char h[5] = {p[1], p[2], p[3], p[4], 0};
                        u32 c = (u32)strtoul(h, nullptr, 16);
                        p += 4;
                        if (c >= 0xD800 && c < 0xDC00 && p + 6 < e && p[1] == '\\' && p[2] == 'u') { char h2[5] = {p[3], p[4], p[5], p[6], 0}; c = 0x10000 + ((c - 0xD800) << 10) + ((u32)strtoul(h2, nullptr, 16) - 0xDC00); p += 6; }
                        if (c < 0x80) out += (char)c;
                        else if (c < 0x800) { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 63)); }
                        else if (c < 0x10000) { out += (char)(0xE0 | (c >> 12)); out += (char)(0x80 | ((c >> 6) & 63)); out += (char)(0x80 | (c & 63)); }
                        else { out += (char)(0xF0 | (c >> 18)); out += (char)(0x80 | ((c >> 12) & 63)); out += (char)(0x80 | ((c >> 6) & 63)); out += (char)(0x80 | (c & 63)); }
                        break;
                    }
                    default: out += *p;
                }
                p++;
            } else out += *p++;
        }
        if (p >= e) return fail("字串沒有結尾");
        p++;
        return true;
    }
    bool val(Json& j, int depth) {
        if (depth > 64) return fail("巢狀太深");
        ws();
        if (p >= e) return fail("內容不完整");
        char c = *p;
        if (c == '{') {
            j = Json::obj(); p++; ws();
            if (p < e && *p == '}') { p++; return true; }
            for (;;) {
                ws();
                if (p >= e || *p != '"') return fail("物件的鍵要用雙引號");
                std::string key;
                if (!str(key)) return false;
                ws();
                if (p >= e || *p != ':') return fail("少了冒號");
                p++;
                Json v;
                if (!val(v, depth + 1)) return false;
                j.k.push_back(key); j.a.push_back(std::move(v));
                ws();
                if (p < e && *p == ',') { p++; ws(); if (p < e && *p == '}') { p++; return true; } continue; }
                if (p < e && *p == '}') { p++; return true; }
                return fail("物件少了逗號或右大括號");
            }
        }
        if (c == '[') {
            j = Json::arr(); p++; ws();
            if (p < e && *p == ']') { p++; return true; }
            for (;;) {
                Json v;
                if (!val(v, depth + 1)) return false;
                j.a.push_back(std::move(v));
                ws();
                if (p < e && *p == ',') { p++; ws(); if (p < e && *p == ']') { p++; return true; } continue; }
                if (p < e && *p == ']') { p++; return true; }
                return fail("陣列少了逗號或右中括號");
            }
        }
        if (c == '"') { j.type = Json::Str; return str(j.s); }
        if (e - p >= 4 && !strncmp(p, "true", 4)) { j = Json(true); p += 4; return true; }
        if (e - p >= 5 && !strncmp(p, "false", 5)) { j = Json(false); p += 5; return true; }
        if (e - p >= 4 && !strncmp(p, "null", 4)) { j = Json(); p += 4; return true; }
        char* end = nullptr;
        f64 v = strtod(p, &end);
        if (end == p) return fail("看不懂的值");
        j = Json(v); p = end;
        return true;
    }
};
void esc(const std::string& s, std::string& o) {
    o += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if (c == '\t') o += "\\t";
        else if (c == '\r') o += "\\r";
        else if ((u8)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    o += '"';
}
// 數字印成「讀回來會是同一個值」的最短寫法。引擎裡大部分的數字原本是 f32：0.1f 印成 0.1，而不是 0.100000001。
void fmtNum(f64 n, char* b, size_t cap) {
    if (!(n == n) || n > 1.7e308 || n < -1.7e308) { snprintf(b, cap, "0"); return; }          // JSON 沒有 NaN／無限大
    if (n > -1e15 && n < 1e15 && n == (f64)(i64)n) { snprintf(b, cap, "%lld", (long long)n); return; }
    if ((f64)(f32)n == n) { for (int p = 6; p <= 9; p++) { snprintf(b, cap, "%.*g", p, n); if ((f32)strtod(b, nullptr) == (f32)n) return; } return; }
    for (int p = 15; p <= 17; p++) { snprintf(b, cap, "%.*g", p, n); if (strtod(b, nullptr) == n) return; }
}
void dumpTo(const Json& j, std::string& o, int indent, int level) {
    auto nl = [&](int l) { if (indent) { o += '\n'; o.append((size_t)(l * indent), ' '); } };
    switch (j.type) {
        case Json::Null: o += "null"; break;
        case Json::Bool: o += j.b ? "true" : "false"; break;
        case Json::Num: { char b[40]; fmtNum(j.n, b, sizeof b); o += b; break; }
        case Json::Str: esc(j.s, o); break;
        case Json::Arr: {
            bool flat = true;
            for (auto& x : j.a) if (x.type == Json::Arr || x.type == Json::Obj) flat = false;
            o += '[';
            for (size_t i = 0; i < j.a.size(); i++) { if (i) o += indent && flat ? ", " : ","; if (!flat) nl(level + 1); dumpTo(j.a[i], o, indent, level + 1); }
            if (!flat && !j.a.empty()) nl(level);
            o += ']';
            break;
        }
        case Json::Obj:
            o += '{';
            for (size_t i = 0; i < j.a.size(); i++) { if (i) o += ','; nl(level + 1); esc(j.k[i], o); o += indent ? ": " : ":"; dumpTo(j.a[i], o, indent, level + 1); }
            if (!j.a.empty()) nl(level);
            o += '}';
            break;
    }
}
}  // namespace

Json Json::parse(const std::string& text, std::string* err) {
    P ps{text.data(), text.data() + text.size(), {}};
    ps.len = (long)text.size();
    Json j;
    bool ok = ps.val(j, 0);
    if (ok) { ps.ws(); if (ps.p != ps.e) ok = ps.fail("結尾有多餘的內容"); }
    if (!ok) { if (err) *err = ps.err; return Json(); }
    if (err) err->clear();
    return j;
}
std::string Json::dump(int indent) const { std::string o; dumpTo(*this, o, indent, 0); return o; }

static inline void fnv64(u64& h, const void* p, size_t n) {
    const u8* b = (const u8*)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; }
}
u64 jsonHash(const Json& j, u64 h) {
    u8 t = (u8)j.type;
    fnv64(h, &t, 1);
    switch (j.type) {
        case Json::Bool: { u8 v = j.b ? 1 : 0; fnv64(h, &v, 1); break; }
        case Json::Num: { i64 q = (i64)(j.n * 10000.0 + (j.n < 0 ? -0.5 : 0.5)); u8 le[8]; for (int i = 0; i < 8; i++) le[i] = (u8)((u64)q >> (i * 8)); fnv64(h, le, 8); break; }
        case Json::Str: fnv64(h, j.s.data(), j.s.size()); break;
        case Json::Arr: for (auto& e : j.a) h = jsonHash(e, h); break;
        case Json::Obj: for (size_t i = 0; i < j.a.size(); i++) { fnv64(h, j.k[i].data(), j.k[i].size()); h = jsonHash(j.a[i], h); } break;
        default: break;
    }
    return h;
}
std::string hex64(u64 v) {
    static const char* D = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 0; i < 16; i++) s[15 - i] = D[(v >> (i * 4)) & 15];
    return s;
}

bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    size_t got = n > 0 ? fread(&out[0], 1, (size_t)n, f) : 0;
    fclose(f);
    return got == out.size();
}
bool writeFile(const std::string& path, const void* data, size_t n) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t w = fwrite(data, 1, n, f);
    fclose(f);
    return w == n;
}

}  // namespace mo
