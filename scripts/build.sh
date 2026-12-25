#!/bin/bash
# 原生建置：build/mooso、build/mooso-server（靜態）、build/mooso-tests，然後跑測試。
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
G=""; command -v ninja >/dev/null 2>&1 && G="-G Ninja"
cmake -S "$R" -B "$R/build" $G -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$R/build" -j
"$R/build/mooso-tests" "$R/examples"
