# mooso-engine：原生的建置（Linux）。瀏覽器用的 WebAssembly 版本走 scripts/build-web.sh。
#
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
#
# 產出：
#   build/mooso          完整的命令列（需要顯示卡的指令在執行時才去找 libEGL／libGLESv2，沒有也能跑其他指令）
#   build/mooso-server   只含後端（serve、bake、export、check），靜態連結：複製到任何 x86-64 Linux 就能跑
#   build/mooso-tests    不需要顯示卡的測試
cmake_minimum_required(VERSION 3.16)
project(mooso LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wno-unused-function -ffp-contract=off)
option(MOOSO_STATIC_SERVER "把 mooso-server 靜態連結" ON)

# 不碰繪圖的部分：生成（人物、道具、動作、世界）、規則、網路、後端
add_library(mooso_core STATIC
  engine/core/json.cpp engine/core/png.cpp
  engine/gen/mesh.cpp engine/gen/lod.cpp engine/gen/skeleton.cpp engine/gen/poly.cpp engine/gen/props.cpp engine/gen/model.cpp engine/gen/flora.cpp engine/gen/body.cpp engine/gen/humanoid.cpp
  engine/anim/rig.cpp engine/anim/motion.cpp engine/anim/library.cpp engine/anim/animator.cpp engine/anim/kimodo.cpp
  engine/world/recipe.cpp engine/world/solids.cpp
  engine/sim/sim.cpp
  engine/app/gamedef.cpp
  engine/net/http.cpp
  engine/server/server.cpp)
target_include_directories(mooso_core PUBLIC ${CMAKE_SOURCE_DIR})

# 繪圖與遊戲執行期
add_library(mooso_gfx STATIC
  engine/gfx/shaders.cpp engine/gfx/render.cpp
  engine/world/world.cpp
  engine/app/game.cpp
  platform/native/egl.cpp platform/native/gl_dyn.cpp)
target_link_libraries(mooso_gfx PUBLIC mooso_core ${CMAKE_DL_LIBS})

add_executable(mooso cli/main.cpp cli/visual.cpp cli/forge.cpp)
target_link_libraries(mooso PRIVATE mooso_gfx pthread)

add_executable(mooso-server cli/main.cpp cli/forge.cpp)
target_compile_definitions(mooso-server PRIVATE MOOSO_NO_GFX)
target_link_libraries(mooso-server PRIVATE mooso_core pthread)
if(MOOSO_STATIC_SERVER)
  target_link_options(mooso-server PRIVATE -static)
endif()

add_executable(mooso-tests tests/tests.cpp)
target_link_libraries(mooso-tests PRIVATE mooso_core pthread)

enable_testing()
add_test(NAME core COMMAND mooso-tests ${CMAKE_SOURCE_DIR}/examples)
