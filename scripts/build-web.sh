#!/bin/bash
# 把引擎編成 WebAssembly（瀏覽器前端）：runtime/web/mooso.wasm
# 需要 wasi-sdk（https://github.com/WebAssembly/wasi-sdk/releases），放在 toolchain/wasi-sdk，或用環境變數 WASI_SDK 指到它。
# 各檔平行編譯，只重編改過的。
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
W=${WASI_SDK:-$R/toolchain/wasi-sdk}
if [ ! -x "$W/bin/clang++" ]; then echo "找不到 wasi-sdk：請把它解壓縮到 $R/toolchain/wasi-sdk，或設定 WASI_SDK"; exit 1; fi
O=$R/build/web/obj
mkdir -p "$O" "$R/runtime/web"
FLAGS="--target=wasm32-wasip1 -std=c++20 -O2 -ffp-contract=off -fno-exceptions -fno-rtti -DNDEBUG -fvisibility=hidden -I$R"
SRCS="engine/core/json.cpp engine/core/png.cpp engine/gen/mesh.cpp engine/gen/lod.cpp engine/gen/skeleton.cpp engine/gen/poly.cpp engine/gen/props.cpp engine/gen/model.cpp engine/gen/flora.cpp engine/gen/body.cpp engine/gen/humanoid.cpp
      engine/gfx/shaders.cpp engine/gfx/render.cpp engine/anim/rig.cpp engine/anim/motion.cpp engine/anim/library.cpp engine/anim/animator.cpp
      engine/world/recipe.cpp engine/world/solids.cpp engine/world/world.cpp engine/sim/sim.cpp engine/app/gamedef.cpp engine/app/game.cpp platform/web/web.cpp"
newest_h=$(ls -t $(find "$R/engine" "$R/platform" -name "*.h") | head -1)
objs=""; fail=0; pids=""
for s in $SRCS; do
  o=$O/$(echo $s | tr '/' '_').o; objs="$objs $o"
  if [ ! -f "$o" ] || [ "$R/$s" -nt "$o" ] || [ "$newest_h" -nt "$o" ]; then
    ( "$W/bin/clang++" $FLAGS -c "$R/$s" -o "$o" 2>&1 | head -30; exit ${PIPESTATUS[0]} ) &
    pids="$pids $!"
  fi
done
for p in $pids; do wait $p || fail=1; done
[ $fail = 0 ] || { echo "編譯失敗"; exit 1; }
"$W/bin/clang++" --target=wasm32-wasip1 -O2 -mexec-model=reactor -fno-exceptions -Wl,-z,stack-size=1048576 -Wl,--strip-debug -Wl,--import-undefined $objs -o "$R/runtime/web/mooso.wasm"
echo "runtime/web/mooso.wasm：$(stat -c %s "$R/runtime/web/mooso.wasm") 位元組"
