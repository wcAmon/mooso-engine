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

**1. 程式化生成人物、人形、環境物件、動作（同一個引擎、同一份 JSON）**

- 人物：24 根骨頭的骨架（和 Kimodo 的 SOMA 骨架對得起來）→ 低面數的樣板身體照身材參數變形 → 一層層穿上 30 種服裝
  （服裝是身體往外推的外殼，不會穿幫）→ Catmull-Clark 細分 → 烘遮蔽 → 頭髮、五官、武器。
  細緻度四級：同一份規格，瀏覽器裡用省的，算力夠的機器用細的（主角級約 7 萬個三角形、0.2 秒；最細 27 萬）。
  長袍、裙子、裙甲的下襬和披風是「被身體推著走」的：每一格由腿和上身的姿勢直接算，腿不會穿出來，布也不會黏在腿上。
- 人形：同一副骨架長成機關人、石魔像、木偶、骷髏（`form`），服裝、武器、動作照用；獸人、鬼、精靈用膚色加角、尖耳、獠牙。
- 環境物件：內建石頭、樹（六種樹形）、木箱、牆、木柵、帳篷、塔…；沒有的用「物件配方」自己組——
  基本形狀加上倒角、細分、噪聲位移、彎曲、風化、陣列、鏡射、表面散佈這些修改器（做法同 Blender 的修改器堆疊，
  在引擎裡用 C++ 重寫，不需要 Blender）。每個物件自動烘遮蔽、產生三級遠近版本。
- 動作：九種武器風格的整套動作（走跑跳、防禦、受擊、倒地、連段）。新招式只要寫「從哪裡揮到哪裡」，
  腳步、重心、命中判定都自己算；同一個動作可以套在任何體型上。
  有顯示卡和 Kimodo 的機器可以再用 `mooso forge` 把它們鍛造成自然的全身動作（武器的路線與判定不變）。
- 世界：地形、多種地貌分區、用字元畫的室內隔間、營地、戰場、擺設、燈、地上的草與碎石、天邊的遠山，全部從一份配方算出來。

**2. 動作和射擊共用一套規則**

近身連段（輕接重變招、重攻擊追加）、防禦與破防、浮空、擊倒、閃避、抓摔、閃到背後、範圍爆發、各種路徑的飛行物；槍械、彈匣、瞄準、後座力、命中即時判定或飛行子彈。
敵人會包圍、輪流出手、防禦、逃跑、吆喝、跳起來攻擊。規則固定每秒 30 步、結果可以重現，瀏覽器和伺服器跑的是同一份程式。
動作遊戲的鏡頭可以設成慢慢跟上、看向前方、衝刺時拉開視野；擋住視線的敵人會自動淡掉；介面有擊破數、連擊數與正在出的招式名。

**3. 光影**

HDR 線性流程：二到四層陽光陰影（依畫質）、聚光燈陰影、每格更新的反射光（探針）、環境遮蔽、
光滑表面的倒影（螢幕空間，濕地板會映出燈和人）、空氣光束、雲影、泛光、自動曝光、ACES 色調映射。
畫質四級，跑不順會自己降。

**4. 匯出與串流**

- `export web`：靜態網頁。`export nomen`：Nomen Land 房間（前端＋房間後端的排行榜）。
  `export server`：Ubuntu 上的單一執行檔，提供網頁、世界串流、排行榜、多人連線。
- 世界切成一塊塊、分遠近層級，前端邊走邊向後端要資料；沒有載入畫面，也沒有場景切換。

文件：[開發教學](docs/tutorial.md)、[原理](docs/principles.md)；各主題的欄位用
`build/mooso describe <tutorial|principles|pack|character|prop|motion|forge|world|deploy|verify>` 查，或直接讀 `docs/`。

## 量到的數字

2026-12-26，RTX 3060，原生執行、1920×1080、含等待顯示卡畫完，每格平均。量的時候這張卡沒有別的工作在跑，
依序量了三輪，每一格的差距都在 2% 以內。（前一天這張卡同時有別的工作在用，同樣的設定量到的數字高出一倍，
例如無雙範例畫質 2 量到 6.3–11.1 ms——和別的程式共用顯示卡時要預留這個空間。）

| 畫質 | 動作範例（62 個角色） | 射擊範例（室內） | 無雙範例（27 個角色） |
|---|---|---|---|
| 0 | 2.0 ms | 1.5 ms | 1.8 ms |
| 1 | 4.5 ms | 4.0 ms | 4.1 ms |
| 2（桌機預設） | 5.6 ms | 4.5 ms | 5.2 ms |
| 3 | 5.8 ms | 4.5 ms | 5.4 ms |

`mooso run --profile` 會列出每個繪圖階段各花多久。瀏覽器（無頭 Chrome、同一張卡、1600×900、畫質 2，各自單獨跑）：無雙 253 fps、射擊 317 fps、動作 271 fps。

- 規則：每格平均 0.01–0.02 ms（每秒固定 30 步、60 個角色以內）。
- 生成：主角級人物（detail 2）約 0.2 秒；無雙範例的八個人物共約 0.4 秒、31 種道具約 0.8 秒（都在載入時當場算，沒有預先烘好的網格）。
- 鍛造：一段動作試 4 個種子約 20 秒；無雙範例的 215 段結果約 1.5 MB。
- 世界：一塊地生成 0.25–0.36 ms，傳輸時平均 3–4 KB。
- 串流：8 公里見方、三種地貌的世界，以時速 288 公里直線飛越——原生版 4.3 公里沒有破洞、最慢一格 18 ms；
  瀏覽器版（Chrome、鎖 60 格）向後端即時要資料與讀預先烘好的區域檔各飛 3.2 公里，都是 0 破洞、0 掉格、
  遊戲每格自己花 3 ms。（這一項是 0.1.0 時量的，之後沒有重量。）
- 多人：兩個瀏覽器連同一台伺服器，伺服器每步 0.09 ms，每人每秒約 47 KB（60 個角色）。（同上，沒有重量。）
- 前端：`mooso.wasm` 1.4 MB、`mooso.js` 75 KB。伺服器執行檔 3.6 MB，靜態連結。

測試：`build/mooso-tests examples`（565 項）。

## 目錄

    engine/core     數學、JSON、PNG
    engine/gen      網格與修改器、骨架、人物、人形、道具、物件配方、樹、減面
    engine/anim     姿勢求解、動作合成、內建動作庫、Kimodo 鍛造（約束、重定向、後處理）
    engine/world    世界配方、地塊生成與編碼、串流、碰撞
    engine/sim      規則（確定性，伺服器與瀏覽器共用）
    engine/gfx      繪圖（OpenGL ES 3 / WebGL2）
    engine/app      把上面接成一個遊戲
    engine/net、engine/server   HTTP／WebSocket 與遊戲後端
    platform/native 無頭 EGL；platform/web 瀏覽器外殼；platform/nomen 房間後端
    cli/            mooso 指令
    runtime/web     編好的 mooso.wasm（匯出時會複製）
    tools/          webtest.py（無頭 Chrome 測試）、nomenshell.py（本機仿 Nomen 房間外框）、kimodo/（鍛造用的工作程式，另外建置）
    examples/       action（風原破陣）、shooter（夜勤）、musou（銀槍無雙：五位可以換的武將、鍛造的動作、自己組的場景物件）
    docs/           mooso describe 讀的文件

改了 `engine/` 之後要重編瀏覽器前端：`scripts/build-web.sh`（需要 wasi-sdk，位置用 `WASI_SDK` 指定，
預設找 `toolchain/wasi-sdk`）。

## 現在做不到的

- 人物與物件是頂點上色，沒有貼圖和法線貼圖；細節靠面數與著色器裡的程序紋理，近看仍然是風格化的模型。
- 沒有自動權重（bone-heat）與布料模擬：服裝的權重抄身體的，披風是用骨頭擺的；樹枝是管子，不是真正的 Skin 修改器。
- 模型都在載入時生成，沒有「在算力夠的機器上先烘好網格再下載」這條路；最細的 detail 3 只適合桌機。
- 鍛造需要另外準備 Kimodo 與顯示卡；沒有鍛造的動作（跳躍、落地、浮空、倒地）仍然是程序化的。
- 倒影是螢幕空間的：畫面外的東西映不出來。沒有光線追蹤；同時有影子的聚光燈最多四盞。
- 碰撞只有角色、地形和方塊；沒有剛體物理。
- 多人是合作模式，瀏覽器沒有做本地預測，網路延遲高時操作會跟著延遲。
- Nomen Land 版是單人加排行榜；房間裡的多人對戰還沒做。
- 換角色（`player.choices`）只有單機支援，連線模式還不行。
- 還沒驗證：真的手機、Safari、內建顯示卡、公開網路上的伺服器。

## 出處

- 人物樣板的比例取自作者自己的低面數人偶套件；物件的基本形狀沿用自己的音樂遊戲 Rotation Notes 的做法。
- 網格修改器、細分、減面（Garland–Heckbert）、樹（Weber–Penn）是照公開的演算法與 Blender 4.5–5.3 的文件重寫的，沒有用到 Blender 的程式碼。
- Kimodo 與 SOMA 骨架是 NVIDIA 的。`tools/kimodo` 連結 kimodo.cpp 來取樣；引擎本體不包含 Kimodo 的程式與模型檔，
  但 `engine/anim/kimodo.cpp` 裡有一份 SOMA 骨架的關節表（名稱、父子關係、長度，經 [kimodo.cpp](https://github.com/localai-org/kimodo.cpp)
  取自 [NVIDIA Kimodo](https://github.com/nv-tlabs/kimodo)，Apache-2.0，改寫成 C++ 陣列；授權文字在 `third_party/kimodo/`），重定向要用。
  `examples/musou` 的 `forge.json` 是用 Kimodo-SOMA-RP-v1.1 生成的結果（NVIDIA Open Model License；NVIDIA 不主張生成結果的所有權）。

## 授權

Copyright 2026 wcAmon。以 [Apache License 2.0](LICENSE) 授權；`third_party/` 與「出處」列出的第三方內容依各自的授權。
