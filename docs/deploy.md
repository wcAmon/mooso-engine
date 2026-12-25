# 匯出與部署

    mooso export web    game.json out/web       # 靜態網頁
    mooso export nomen  game.json out/room      # Nomen Land 房間（前端＋房間後端）
    mooso export server game.json out/srv [--multiplayer]   # Ubuntu 伺服器

三種都是同一個前端：`mooso.js`＋`mooso.wasm`（同一份 C++ 引擎編成 WebAssembly，WebGL2 繪圖）。
差別在世界和資料從哪裡來。

## 世界從哪裡來（--world）

| 值 | 做法 | 適合 |
|---|---|---|
| `local` | 配方放在遊戲包裡，瀏覽器自己算每一塊 | 預設（web、nomen）。最簡單，不需要後端 |
| `regions` | 匯出時先把整個世界算好，存成一個個區域檔（`world/r層_x_z.json`，一檔 8×8 塊）；瀏覽器走到哪抓到哪 | 靜態主機上的大世界；不想讓瀏覽器花時間算 |
| `service` | 瀏覽器向後端要每一塊：`GET /world/node/層/x/z`，後端當場算（有快取） | 預設（server）。配方不離開伺服器；世界可以很大 |

三種在畫面上完全一樣。不管哪一種，玩家移動時前面的地塊會先載入，遠處先用粗的版本，
所以沒有「載入中」的畫面，也沒有場景切換。用 `mooso fly`（原生）或 `tools/webtest.py --fly`（瀏覽器）量。

一塊地的資料平均約 3–4 KB（已壓縮）。`regions` 的檔案大小：8 km 見方的世界約 95 MB。
Nomen Land 的房間最多 200 MiB、2000 個檔，世界大的話用 `local`。

也可以單獨烘：`mooso bake game.json out/world`。

## web：靜態網頁

輸出 `index.html`、`mooso.js`、`mooso.wasm`、`game.json`（加上 `world/`）。放到任何靜態主機。
本機試玩：`mooso serve out/web --port 8080`（一定要用 http 開，不能直接點開檔案）。

## nomen：Nomen Land 房間

輸出的資料夾就是一個 living room 的套件：

| 檔案 | 作用 |
|---|---|
| `index.html` | 房間的頁面 |
| `mooso.js`、`engine.js` | 前端；`engine.js` 是引擎本體（wasm 包成文字，因為房間不能放 .wasm 檔） |
| `game.json` | 遊戲包 |
| `server.js` | 房間的後端：排行榜（存在房間的資料庫），成績廣播給所有人 |
| `world/` | 只有 `--world regions` 才有 |
| `dev/` | 原始的遊戲包與說明（給之後修改的人看，訪客看不到） |

已經照房間的規定處理：只用相對路徑、不用 localStorage、重新載入走 `nomen/site`、右上角 52×52 留空、
畫面遺失 5 秒後顯示重新載入、像素比上限 2。
上傳前先在本機用仿房間外框測：

    python3 tools/nomenshell.py out/room --port 8960      # 會照站上的上限檢查套件
    python3 tools/webtest.py "http://localhost:8960/" --seconds 60

上傳用 Nomen 的 MCP 工具（`create_living_room` 加 `trial: true` 先開試播房 → `put_room_files`；
確認沒問題、而且擁有者同意之後才 `go_live`）。
目前 Nomen 版是單人＋共用排行榜；多人對戰要用伺服器版。

## server：Ubuntu 伺服器

    mooso export server game.json out/srv --multiplayer
    scp -r out/srv user@host:/opt/mygame
    ssh user@host /opt/mygame/mooso-server serve /opt/mygame --port 8080

輸出的資料夾可以整個搬走，裡面的 `mooso-server` 是靜態連結的單一執行檔（不需要安裝任何東西、不需要顯示卡）。
`README.md` 和 `mooso.service` 說明怎麼設成 systemd 服務、怎麼放在 nginx／Caddy 後面加上 https。

| 路徑 | 作用 |
|---|---|
| `/` | 網頁（`public/`） |
| `GET /world/header`、`/world/node/層/x/z` | 世界串流 |
| `GET /api/info` | 狀態：人數、每步花多久、送出多少塊 |
| `GET /api/scores`、`POST /api/score` | 排行榜（存在 `data/scores.json`） |
| `WS /play` | 多人：伺服器跑規則，每一步把每個人看得到的狀態送出去 |
| `GET /healthz` | 活著就回 ok |

公開的 `game.json` 不含世界配方和規則細節（那些留在伺服器上的完整版）。

### 多人（--multiplayer）

合作模式：大家在同一個戰場打同一批敵人，規則全部在伺服器上算（每秒 30 步），瀏覽器只送按鍵（一次 10 個位元組）、
收狀態（一份快照幾百個位元組）。一場結束 8 秒後自動開下一場。
`mooso serve` 的選項：`--max-players 8`、`--no-multiplayer`、`--host`、`--port`、`--quiet`。
測試：`python3 tools/webtest.py http://127.0.0.1:8080/ --clients 2`。

## 畫質與裝置

前端有四級畫質（0 最省–3 最高），開場照裝置挑一級，跑不順會自己降、有餘裕會升回來。
網址參數：`?q=0`–`3` 指定畫質、`?debug=1` 顯示每格的數字、`?bot=1` 自動操作、`?fly=60` 飛越測試。
