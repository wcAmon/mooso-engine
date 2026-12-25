#!/usr/bin/env python3
"""把低面數人偶套件（lowpoly-mannequin-kit 的 out/*.glb）的素體轉成引擎內建的身體樣板 engine/gen/bodydata.inc。

    uv run --with numpy python3 tools/kit2cpp.py <套件的 out 資料夾> > engine/gen/bodydata.inc

樣板是一個 428 個頂點、426 個四邊形的封閉網格（控制網格），六種體型共用同一套拓撲與蒙皮權重，只有頂點位置與關節位置不同。
引擎拿它當細分曲面的控制網格（engine/gen/body.cpp）。座標換成引擎的慣例：面向 -Z、右手在 +X、公尺。
只在套件改版時才需要重跑；一般建置不需要 Python。"""
import json
import struct
import sys
from pathlib import Path

import numpy as np

CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
TYPES = ["adult_m", "adult_f", "child_m", "child_f", "elder_m", "elder_f"]


class Glb:
    def __init__(self, path):
        b = Path(path).read_bytes()
        n, = struct.unpack("<I", b[12:16])
        self.j = json.loads(b[20:20 + n])
        self.bin = b[20 + n + 8:]
        self.nodes = self.j["nodes"]
        self.by = {x["name"]: i for i, x in enumerate(self.nodes)}

    def acc(self, i):
        a = self.j["accessors"][i]
        v = self.j["bufferViews"][a["bufferView"]]
        dt, nc = np.dtype(CT[a["componentType"]]), NC[a["type"]]
        off = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        stride = v.get("byteStride") or dt.itemsize * nc
        raw = np.frombuffer(self.bin, np.uint8, count=stride * (a["count"] - 1) + dt.itemsize * nc, offset=off)
        out = np.lib.stride_tricks.as_strided(raw, (a["count"], dt.itemsize * nc), (stride, 1)).copy().view(dt).reshape(a["count"], nc)
        if a.get("normalized"):
            out = out.astype(np.float64) / np.iinfo(dt).max
        return out

    def body(self):
        p = self.j["meshes"][self.nodes[self.by["Body"]]["mesh"]]["primitives"][0]
        at = p["attributes"]
        return self.acc(at["POSITION"]).astype(float), self.acc(at["JOINTS_0"]).astype(int), self.acc(at["WEIGHTS_0"]).astype(float)

    def joints(self):
        par = {c: k for k, x in enumerate(self.nodes) for c in x.get("children", [])}
        w = np.zeros((24, 3))
        for i in range(24):
            w[i] = np.array(self.nodes[i]["translation"]) + (w[par[i]] if i in par else 0)
        return w


def main():
    kit = Path(sys.argv[1])
    ref = Glb(kit / "adult_m.glb")
    pos, jj, ww = ref.body()
    key, inv = np.unique(np.round(pos, 5), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    nv, nq = len(key), len(pos) // 4
    quads = np.array([[inv[4 * q + k] for k in range(4)] for q in range(nq)])
    J, W = np.zeros((nv, 4), int), np.zeros((nv, 4))
    for vi, u in enumerate(inv):
        J[u], W[u] = jj[vi], ww[vi]
    flip = np.array([-1.0, 1.0, -1.0])             # 套件面向 +Z、左手 +X → 引擎面向 -Z、右手 +X（繞 Y 轉半圈）
    out = []
    out.append("// 由 tools/kit2cpp.py 從 lowpoly-mannequin-kit 的素體產生，不要手改。單位 0.1 mm。")
    out.append(f"static const int KIT_NV = {nv}, KIT_NQ = {nq}, KIT_NT = {len(TYPES)};")
    out.append("static const u16 KIT_QUAD[KIT_NQ][4] = {" + ",".join("{%d,%d,%d,%d}" % tuple(q) for q in quads) + "};")
    # 權重：每個頂點最多三根骨頭
    rows = []
    for v in range(nv):
        o = np.argsort(-W[v])[:3]
        w8 = np.round(W[v][o] / W[v][o].sum() * 255).astype(int)
        w8[0] += 255 - w8.sum()
        rows.append("{%d,%d,%d,%d,%d,%d}" % (J[v][o[0]], J[v][o[1]] if w8[1] else 0, J[v][o[2]] if w8[2] else 0, w8[0], w8[1], w8[2]))
    out.append("static const u8 KIT_SKIN[KIT_NV][6] = {" + ",".join(rows) + "};")
    P, JT, HT = [], [], []
    for t in TYPES:
        g = Glb(kit / (t + ".glb"))
        p, _, _ = g.body()
        v = np.zeros((nv, 3))
        seen = np.zeros(nv, bool)
        for vi, u in enumerate(inv):
            if seen[u]:
                assert np.abs(v[u] - p[vi]).max() < 2e-5, (t, u)
            v[u], seen[u] = p[vi], True
        assert seen.all()
        P.append(np.round(v * flip * 10000).astype(int))
        JT.append(np.round(g.joints() * flip * 10000).astype(int))
        HT.append(v[:, 1].max())
    out.append("static const i16 KIT_POS[KIT_NT][KIT_NV][3] = {" + ",\n".join("{" + ",".join("{%d,%d,%d}" % tuple(r) for r in p) + "}" for p in P) + "};")
    out.append("static const i16 KIT_JOINT[KIT_NT][24][3] = {" + ",\n".join("{" + ",".join("{%d,%d,%d}" % tuple(r) for r in p) + "}" for p in JT) + "};")
    out.append("static const f32 KIT_HEIGHT[KIT_NT] = {" + ",".join("%.4ff" % h for h in HT) + "};")
    print("\n".join(out))


if __name__ == "__main__":
    main()
