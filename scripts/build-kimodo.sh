#!/bin/sh
# 建置 mooso-kimodo（動作鍛造用的工作程式）。它連結已經建好的 kimodo.cpp，不會改動它。
#   用法：scripts/build-kimodo.sh [kimodo.cpp 的路徑]      （或設定 KIMODO_DIR；預設 ~/projects/media-engine/kimodo/kimodo.cpp）
# 需要：g++ 14 以上（C++23）、kimodo.cpp 已經用它自己的方式建好（build/release 底下有 ggml 的函式庫）。
set -e
K=${1:-${KIMODO_DIR:-$HOME/projects/media-engine/kimodo/kimodo.cpp}}
R=$(cd "$(dirname "$0")/.." && pwd)
G=$K/build/release/ggml/src
if [ ! -f "$K/src/denoiser.cpp" ] || [ ! -d "$G" ]; then echo "找不到建好的 kimodo.cpp：$K（請先照它的說明建置，或把路徑當參數傳進來）"; exit 1; fi
OBJ=$R/build/kimodo; mkdir -p "$OBJ"
DEF="-DGGML_BACKEND_SHARED -DGGML_SHARED -DGGML_USE_CPU -DGGML_USE_VULKAN -DKIMODO_HAVE_GGML=1 -DKIMODO_HAVE_GGML_VULKAN=1"
pids=""
for f in "$R/tools/kimodo/mooso_kimodo.cpp" "$K/src/gguf.cpp" "$K/src/ggml_weights.cpp" "$K/src/denoiser.cpp" "$K/src/diffusion.cpp" \
         "$K/src/motion_rep.cpp" "$K/src/motion_decode.cpp" "$K/src/llm_text_encoder.cpp" "$K/src/llm_tokenizer.cpp"; do
  X=""; [ "$(basename "$f")" = ggml_weights.cpp ] && X="-Dsetenv=kmd_setenv"
  g++ -O3 -DNDEBUG -std=c++23 $DEF $X -I"$K/src" -I"$K/include" -I"$K/ggml/include" -c "$f" -o "$OBJ/$(basename "$f" .cpp).o" & pids="$pids $!"
done
fail=0; for p in $pids; do wait "$p" || fail=1; done
[ $fail = 0 ] || { echo "編譯失敗"; exit 1; }
g++ "$OBJ"/mooso_kimodo.o "$OBJ"/gguf.o "$OBJ"/ggml_weights.o "$OBJ"/denoiser.o "$OBJ"/diffusion.o "$OBJ"/motion_rep.o "$OBJ"/motion_decode.o \
  "$OBJ"/llm_text_encoder.o "$OBJ"/llm_tokenizer.o -L"$G" -L"$G/ggml-vulkan" -lggml -lggml-vulkan -lggml-cpu -lggml-base \
  -Wl,-rpath,"$G:$G/ggml-vulkan" -o "$R/build/mooso-kimodo"
echo "build/mooso-kimodo 建好了（模型檔在 $K：models/kimodo-soma-rp-v1.1-f32.gguf、Llama-3-Kimodo-Q8_0.gguf）"
