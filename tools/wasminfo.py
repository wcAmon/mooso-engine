#!/usr/bin/env python3
"""列出一個 .wasm 的 import、export 與記憶體設定（不需要額外套件）。
用法：python3 tools/wasminfo.py build/web/mooso.wasm [--json]
匯出 Nomen Land 的 match.wasm 時用它確認「沒有任何 import」。"""
import json
import sys


def leb(b, i):
    r = s = 0
    while True:
        c = b[i]; i += 1
        r |= (c & 0x7F) << s; s += 7
        if not c & 0x80:
            return r, i


def name(b, i):
    n, i = leb(b, i)
    return b[i:i + n].decode("utf-8", "replace"), i + n


def limits(b, i):
    flags = b[i]; i += 1
    lo, i = leb(b, i)
    hi = None
    if flags & 1:
        hi, i = leb(b, i)
    return (lo, hi), i


def info(path):
    b = open(path, "rb").read()
    if b[:4] != b"\0asm":
        raise SystemExit("不是 wasm 檔")
    out = {"size": len(b), "imports": [], "exports": [], "memory": None}
    i = 8
    while i < len(b):
        sid = b[i]; i += 1
        n, i = leb(b, i)
        end = i + n
        if sid == 2:
            cnt, j = leb(b, i)
            for _ in range(cnt):
                mod, j = name(b, j); fld, j = name(b, j)
                kind = b[j]; j += 1
                if kind == 0: _, j = leb(b, j)
                elif kind == 1: j += 1; _, j = limits(b, j)
                elif kind == 2: _, j = limits(b, j)
                elif kind == 3: j += 2
                elif kind == 4: j += 1; _, j = leb(b, j)
                out["imports"].append([mod, fld, ["func", "table", "memory", "global", "tag"][kind]])
        elif sid == 5:
            cnt, j = leb(b, i)
            if cnt:
                out["memory"], j = limits(b, j)
        elif sid == 7:
            cnt, j = leb(b, i)
            for _ in range(cnt):
                nm, j = name(b, j)
                kind = b[j]; j += 1
                _, j = leb(b, j)
                out["exports"].append([nm, ["func", "table", "memory", "global", "tag"][kind]])
        i = end
    return out


if __name__ == "__main__":
    r = info(sys.argv[1])
    if "--json" in sys.argv:
        print(json.dumps(r))
    else:
        print("大小 %d 位元組；記憶體（64 KiB 頁）起始 %s 上限 %s" % (r["size"], r["memory"][0] if r["memory"] else "-", r["memory"][1] if r["memory"] else "-"))
        print("import %d 個：" % len(r["imports"]))
        mods = {}
        for m, f, k in r["imports"]:
            mods.setdefault(m, []).append(f)
        for m, fs in mods.items():
            print("  %s（%d）：%s" % (m, len(fs), " ".join(fs)))
        print("export %d 個：%s" % (len(r["exports"]), " ".join(n for n, _ in r["exports"])))
