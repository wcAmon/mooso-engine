#!/usr/bin/env python3
"""從 engine/gfx/gl.h 的宣告產生 platform/native/gl_dyn.cpp。

原生版不在連結時綁定 libGLESv2，而是執行到要畫圖時才 dlopen：
沒有顯示卡、沒裝 GL 的機器（多數伺服器與容器）照樣能跑不需要畫面的指令（check、bake、export、serve）。
gl.h 加了新函式之後重跑一次：python3 tools/gen_gl_dyn.py"""
import os
import re

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = open(os.path.join(root, "engine/gfx/gl.h"), encoding="utf-8").read()
funcs = re.findall(r"^GLAPI\s+(.+?)\s*\b(gl\w+)\((.*?)\);", src, re.M)
out = ["// 由 tools/gen_gl_dyn.py 從 engine/gfx/gl.h 產生，不要手改。", "// 每個 GL 函式是一個小跳板，第一次要畫圖時才從 libGLESv2 找到真正的位址。",
       "#include <dlfcn.h>", "", "#include <initializer_list>", "", '#include "../../engine/gfx/gl.h"', '#include "egl.h"', "", "namespace {", "void* g_lib = nullptr;"]
for ret, name, params in funcs:
    out.append("%s (*p_%s)(%s) = nullptr;" % (ret, name, params))
out += ["}  // namespace", "", 'extern "C" {']
for ret, name, params in funcs:
    ps = [p.strip() for p in params.split(",")] if params.strip() not in ("", "void") else []
    decl = ", ".join("%s a%d" % (p, i) for i, p in enumerate(ps)) or "void"
    call = ", ".join("a%d" % i for i in range(len(ps)))
    out.append("%s %s(%s) { %sp_%s(%s); }" % (ret, name, decl, "" if ret == "void" else "return ", name, call))
out += ["}", "", "namespace mo {", "void* glDynSym(const char* name) { return g_lib ? dlsym(g_lib, name) : nullptr; }",
        "bool glDynLoad(const char** missing) {", "    if (g_lib) return true;",
        '    for (const char* n : {"libGLESv2.so.2", "libGLESv2.so"}) { g_lib = dlopen(n, RTLD_NOW | RTLD_GLOBAL); if (g_lib) break; }',
        '    if (!g_lib) { if (missing) *missing = "libGLESv2.so.2"; return false; }']
for ret, name, params in funcs:
    out.append('    p_%s = (%s (*)(%s))dlsym(g_lib, "%s"); if (!p_%s) { if (missing) *missing = "%s"; return false; }' % (name, ret, params, name, name, name))
out += ["    return true;", "}", "}  // namespace mo", ""]
open(os.path.join(root, "platform/native/gl_dyn.cpp"), "w", encoding="utf-8").write("\n".join(out))
print("%d 個函式 → platform/native/gl_dyn.cpp" % len(funcs))
