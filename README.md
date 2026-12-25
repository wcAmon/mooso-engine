# mooso-engine

給 agent 用的動作／射擊遊戲引擎。純 C++20，沒有第三方函式庫。

一個遊戲就是一個 `game.json`：用參數描述人物、動作、世界和規則，引擎把它們算出來。
不需要模型檔、貼圖、動作檔，也不需要開視窗——每個步驟都有指令可以輸出圖片和數字來檢查。

    scripts/build.sh                                      # 建置並跑測試（需要 g++ 或 clang、cmake）
    build/mooso new mygame --template action              # 或 shooter
    build/mooso check mygame/game.json
    build/mooso run mygame/game.json --bot --out /tmp/run # 自動玩一場，存截圖
    build/mooso export web mygame/game.json out/web       # 或 nomen、server
    build/mooso describe                                  # 遊戲包怎麼寫

## 它做什麼

**1. 程式化生成人物、環境、動作（同一個引擎、同一份 JSON）**

- 人物：身材參數 → 一層層穿上 30 種服裝 → 算出表面 → 自動綁到 24 根骨頭；另外自動產生兩個省面數的版本。
- 動作：九種武器風格的整套動作（走跑跳、防禦、受擊、倒地、連段）。新招式只要寫「從哪裡揮到哪裡」，
  腳步、重心、命中判定都自己算；同一個動作可以套在任何體型上。
- 世界：地形、多種地貌分區、用字元畫的室內隔間、營地、擺設、燈，全部從一份配方算出來。
- 物件生成用的是和 Rotation Notes（本機的音樂遊戲）同一套做法：車床、擠出、管狀、圓角方塊等基本形狀組合。

**2. 動作和射擊共用一套規則**

近身連段（輕接重變招、重攻擊追加）、防禦與破防、浮空、擊倒、閃避、抓摔、閃到背後、範圍爆發、各種路徑的飛行物；槍械、彈匣、瞄準、後座力、命中即時判定或飛行子彈。
敵人會包圍、輪流出手、防禦、逃跑、吆喝、跳起來攻擊。規則固定每秒 30 步、結果可以重現，瀏覽器和伺服器跑的是同一份程式。

**3. 光影**

HDR 線性流程：二到四層陽光陰影（依畫質）、聚光燈陰影、每格更新的反射光（探針）、環境遮蔽、空氣光束、雲影、泛光、自動曝光、ACES 色調映射。
畫質四級，跑不順會自己降。

**4. 匯出與串流**

- `export web`：靜態網頁。`export nomen`：Nomen Land 房間（前端＋房間後端的排行榜）。
  `export server`：Ubuntu 上的單一執行檔，提供網頁、世界串流、排行榜、多人連線。
- 世界切成一塊塊、分遠近層級，前端邊走邊向後端要資料；沒有載入畫面，也沒有場景切換。

文件：[開發教學](docs/tutorial.md)、[原理](docs/principles.md)；各主題的欄位用
`build/mooso describe <tutorial|principles|pack|character|motion|world|deploy|verify>` 查，或直接讀 `docs/`。

## 量到的數字

2026-12-25，RTX 3060（同時還有別的工作在用這張卡），原生執行、1920×1080、含等待顯示卡畫完：

| 畫質 | 動作範例（62 個角色） | 射擊範例（室內） |
|---|---|---|
| 0 | 1.4 ms | 1.5 ms |
| 1 | 3.7 ms | 3.9 ms |
| 2（桌機預設） | 4.5 ms | 3.9 ms |
| 3 | 4.7 ms | 3.8 ms |

- 規則：每步約 0.03 ms（120 個角色）。生成一個主角級人物約 1.3 秒；動作範例的三種人物載入共約 2 秒。
- 世界：一塊地生成 0.25–0.36 ms，傳輸時平均 3–4 KB。
- 串流：8 公里見方、三種地貌的世界，以時速 288 公里直線飛越——原生版 4.3 公里沒有破洞、最慢一格 18 ms；
  瀏覽器版（Chrome、鎖 60 格）向後端即時要資料與讀預先烘好的區域檔各飛 3.2 公里，都是 0 破洞、0 掉格、
  遊戲每格自己花 3 ms。
- 多人：兩個瀏覽器連同一台伺服器，伺服器每步 0.09 ms，每人每秒約 47 KB（60 個角色）。
- 前端：`mooso.wasm` 0.8 MB、`mooso.js` 64 KB。伺服器執行檔 2.5 MB，靜態連結。

測試：`build/mooso-tests examples`（352 項）。

## 目錄

    engine/core     數學、JSON、PNG
    engine/gen      網格、骨架、人物、道具的生成
    engine/anim     姿勢求解、動作合成、內建動作庫
    engine/world    世界配方、地塊生成與編碼、串流、碰撞
    engine/sim      規則（確定性，伺服器與瀏覽器共用）
    engine/gfx      繪圖（OpenGL ES 3 / WebGL2）
    engine/app      把上面接成一個遊戲
    engine/net、engine/server   HTTP／WebSocket 與遊戲後端
    platform/native 無頭 EGL；platform/web 瀏覽器外殼；platform/nomen 房間後端
    cli/            mooso 指令
    runtime/web     編好的 mooso.wasm（匯出時會複製）
    tools/          webtest.py（無頭 Chrome 測試）、nomenshell.py（本機仿 Nomen 房間外框）
    examples/       action（風原破陣）、shooter（夜勤）、musou（銀槍無雙：五位可以換的武將）
    docs/           mooso describe 讀的文件

改了 `engine/` 之後要重編瀏覽器前端：`scripts/build-web.sh`（需要 wasi-sdk，位置用 `WASI_SDK` 指定，
預設找 `toolchain/wasi-sdk`）。

## 現在做不到的

- 人物是低到中面數、頂點上色，沒有貼圖和法線貼圖。
- 動作是算出來的，不如動作捕捉或神經網路模型自然。
- 沒有螢幕空間反射、沒有光線追蹤；同時有影子的聚光燈最多四盞。
- 碰撞只有角色、地形和方塊；沒有剛體物理、沒有布料（披風是用骨頭擺的）。
- 多人是合作模式，瀏覽器沒有做本地預測，網路延遲高時操作會跟著延遲。
- Nomen Land 版是單人加排行榜；房間裡的多人對戰還沒做。
- 換角色（`player.choices`）只有單機支援，連線模式還不行。
- 還沒驗證：真的手機、Safari、內建顯示卡、公開網路上的伺服器。
