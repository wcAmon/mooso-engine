// 小型 JSON：agent 給引擎的規格、引擎吐出的資料都用它。物件保留鍵的順序。
#pragma once
#include <string>
#include <vector>

#include "math.h"

namespace mo {

struct Json {
    enum Type : u8 { Null, Bool, Num, Str, Arr, Obj };
    Type type = Null;
    bool b = false;
    f64 n = 0;
    std::string s;
    std::vector<Json> a;                                   // 陣列的元素；物件的值
    std::vector<std::string> k;                            // 物件的鍵（和 a 一一對應）

    Json() {}
    Json(f64 v) : type(Num), n(v) {}
    Json(int v) : type(Num), n(v) {}
    Json(bool v) : type(Bool), b(v) {}
    Json(const char* v) : type(Str), s(v) {}
    Json(const std::string& v) : type(Str), s(v) {}
    static Json arr() { Json j; j.type = Arr; return j; }
    static Json obj() { Json j; j.type = Obj; return j; }
    static Json vec(Vec3 v) { Json j = arr(); j.a = {Json(v.x), Json(v.y), Json(v.z)}; return j; }

    bool isNull() const { return type == Null; }
    bool isObj() const { return type == Obj; }
    bool isArr() const { return type == Arr; }
    bool isNum() const { return type == Num; }
    bool isStr() const { return type == Str; }
    size_t size() const { return a.size(); }
    const Json& operator[](const char* key) const;         // 沒有這個鍵回 Null
    const Json& operator[](size_t i) const { static Json nul; return i < a.size() ? a[i] : nul; }
    const Json& operator[](int i) const { return (*this)[(size_t)i]; }
    bool has(const char* key) const { return !(*this)[key].isNull(); }
    Json& set(const std::string& key, const Json& v);      // 物件：設定或新增
    Json& push(const Json& v) { if (type != Arr) { type = Arr; a.clear(); } a.push_back(v); return a.back(); }

    f64 num(f64 d = 0) const { return type == Num ? n : type == Bool ? (b ? 1 : 0) : d; }
    f32 f(f32 d = 0) const { return (f32)num(d); }
    int i(int d = 0) const { return type == Num ? (int)n : d; }
    bool boolean(bool d = false) const { return type == Bool ? b : type == Num ? n != 0 : d; }
    const std::string& str(const std::string& d = empty()) const { return type == Str ? s : d; }
    Vec3 vec3(Vec3 d = Vec3(0)) const { return type == Arr && a.size() >= 3 ? Vec3(a[0].f(), a[1].f(), a[2].f()) : d; }
    Rgb8 color(Rgb8 d = {200, 200, 200}) const;             // "#rrggbb" 或 [r,g,b]（0–1）
    // 取物件的欄位，沒有就用預設值
    f32 f(const char* key, f32 d) const { return (*this)[key].f(d); }
    int i(const char* key, int d) const { return (*this)[key].i(d); }
    bool boolean(const char* key, bool d) const { return (*this)[key].boolean(d); }
    std::string str(const char* key, const std::string& d) const { return (*this)[key].str(d); }
    Rgb8 color(const char* key, Rgb8 d) const { return (*this)[key].color(d); }
    Vec3 vec3(const char* key, Vec3 d) const { return (*this)[key].vec3(d); }

    static Json parse(const std::string& text, std::string* err = nullptr);
    std::string dump(int indent = 0) const;
    static const std::string& empty() { static std::string e; return e; }
};

// 檢查用：開著的時候，記下所有被讀過的鍵。生成器跑完之後，規格裡沒被讀過的鍵就是「寫了卻沒有用」的（多半是拼錯）。
// 用法：JsonTrace t; …跑生成器…; t.used("height")。同一時間只有最裡面那一個在記
struct JsonTrace {
    std::vector<std::string> keys;       // 排序好、不重複（used() 第一次被叫時整理）
    JsonTrace();
    ~JsonTrace();
    bool used(const std::string& key);
    void note(const char* key);
private:
    JsonTrace* prev = nullptr;
    bool sorted = false;
};

// 內容的雜湊（FNV-1a 64 位元）。數字取到小數第四位，所以寫出去再讀回來、或換一個平台，算出來的值都一樣。
u64 jsonHash(const Json& j, u64 h = 1469598103934665603ULL);
std::string hex64(u64 v);

bool readFile(const std::string& path, std::string& out);
bool writeFile(const std::string& path, const void* data, size_t n);
inline bool writeFile(const std::string& path, const std::string& s) { return writeFile(path, s.data(), s.size()); }

}  // namespace mo
