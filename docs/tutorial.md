# 開發教學：從零做出一個遊戲並放上線

照著做一遍大約半小時。每一步都有指令可以確認結果。引擎內部怎麼運作見 `principles`。

## 0. 建置

需要 g++ 或 clang（C++20）、cmake。繪圖指令需要 EGL（有顯示卡，或 Mesa 軟體繪圖）。

    git clone https://github.com/wcAmon/mooso-engine && cd mooso-engine
    scripts/build.sh              # 建置並跑測試，產生 build/mooso、build/mooso-server、build/mooso-tests

`runtime/web/mooso.wasm` 已經編好放在 repo 裡；只有改了 `engine/` 才需要重編（第 7 節）。

## 1. 開一個新遊戲

    build/mooso new mygame --template action     # 或 shooter
    build/mooso check mygame/game.json
    build/mooso run mygame/game.json --bot --seconds 30 --out /tmp/run

`check` 列出世界大小、人物、原型、招式數，並指出寫錯或可疑的地方。
`run --bot` 讓引擎自己玩一場，印出擊破數、血量、每格花的時間，截圖存在 `--out`。
之後只改 `mygame/game.json` 這一個檔。它的大結構：

    title, mode          標題；"action" 或 "shooter"
    world                世界配方（地形、分區、建築）          → mooso describe world
    characters           人物的長相（身材、服裝、武器）        → mooso describe character
    motions              自己寫的動作（可省略，用內建的）      → mooso describe motion
    projectiles          飛行物（箭、衝擊波、子彈）
    archetypes           原型＝人物＋動作風格＋數值＋招式表    → mooso describe pack
    spawns, objective    敵人從哪裡來、怎樣算贏
    player, camera, controls

## 2. 改人物

把主角換成穿皮甲、拿巨劍的人——改 `characters.general`：

    "general": {
      "detail": 2,
      "body": {"height": 1.95, "build": 0.9, "shoulders": 1.2},
      "skin": "#bf8a63", "hair": {"style": "short", "color": "#2f251f"},
      "outfit": [
        {"type": "tunic", "color": "#7b8a74", "sleeve": "short"},
        {"type": "pants", "color": "#4c5044"},
        {"type": "boots", "color": "#33231a", "height": 0.4},
        {"type": "vest", "color": "#69482f", "material": "leather"},
        {"type": "pauldrons", "material": "leather", "color": "#69482f", "side": "L"}
      ],
      "weapons": [{"type": "greatsword", "length": 1.8}]
    }

然後把原型的 `"style"` 改成 `"greatsword"`（動作風格要配武器），看結果：

    build/mooso character mygame/game.json general /tmp/hero.png

圖上由左到右是正面、斜前、側面、背面、低面數版本。服裝是照順序一層層穿上去的，後面的蓋住前面的。

## 3. 寫一招新的招式

招式有兩個部分：**動作**（看起來怎麼動）和**數值**（打多痛、有什麼效果）。

先在最外層加一個自己的動作集，寫兩段新動作。`strokes` 的每一下只要寫從哪裡揮到哪裡
（`[方位角, 仰角]`，度；方位角正值在右邊，仰角正值在上面）：

    "motions": {"mine": {"clips": [
      {"name": "quake", "base": "spear", "recover": 0.5,
       "strokes": [{"from": [0, 150], "to": [0, -70], "windup": 0.4, "swing": 0.1, "hold": 0.3, "power": 1.5}]},
      {"name": "wave3", "base": "spear", "recover": 0.45,
       "strokes": [{"thrust": [0, 0], "lunge": 0.5, "windup": 0.3, "swing": 0.14, "hold": 0.2}]}
    ]}}

`quake` 是從頭頂劈到地面，`wave3` 是往前跨半個身高的突刺。把它畫出來看：

    build/mooso motion mygame/game.json general quake /tmp/quake.png

輸出會告訴你這段動作幾秒、有哪些事件；圖是連續格。接著加一種飛行物，並在主角的原型上接起來：

    "projectiles": [ …,
      {"name": "spike", "speed": 26, "life": 0.6, "radius": 0.9, "damage": 20, "knock": 6,
       "pierce": 99, "look": "lance", "color": "#ff7a4a"} ],

    "archetypes": [{
      "name": "general", "character": "general", "style": "spear", "hero": true, "hp": 1500,
      "motions": "mine",
      "heavy": ["heavy1", "heavy2", "heavy3", "quake", "wave3"],
      "moves": {
        "quake": {"title": "震地", "armor": 2, "hits": [
          {"damage": 10},
          {"t": [0.48, 0.56], "burst": 7, "fwd": 0.8, "damage": 40, "knock": 4, "launch": 7, "flags": ["guardBreak"]}]},
        "wave3": {"title": "突刺波", "hits": [{"damage": 14}], "shots": [
          {"t": 0.38, "projectile": "spike"},
          {"t": 0.38, "projectile": "spike", "az": -20},
          {"t": 0.38, "projectile": "spike", "az": 20}]}
      }
    }]

- `heavy` 是重攻擊表：直接按重攻擊出第 1 招，「輕 重」出第 2 招，「輕 輕 輕 重」出第 4 招（`quake`）。
- `hits` 的第一項對應動作裡的第一下（時間與方向由動作決定）；多寫的項目要自己給時間 `t`。
  這裡第二項是半徑 7 公尺的範圍爆發（`burst`），中心在身前 0.8 公尺，會把人打上天並破防。
- `shots` 在 0.38 秒時往前、左 20 度、右 20 度各放一道 `spike`。
- `armor: 2` 表示出招中不會被打斷。

確認連段真的出得來——寫一份腳本 `combo.json`，照人的速度按「輕 輕 輕 重」再截圖：

    [{"bot": false, "for": 3},
     {"press": "light", "for": 0.3}, {"press": "light", "for": 0.3}, {"press": "light", "for": 0.3},
     {"press": "heavy", "for": 0.9, "say": "quake"},
     {"for": 0.1, "shot": "quake.png"}]

    build/mooso run mygame/game.json --script combo.json --out /tmp/combo

`say` 會印出那一刻的狀態，包含正在出哪一招。

## 4. 敵人、出生點、目標

敵人也是原型，多了 AI 的參數：

    {"name": "grunt", "character": "grunt", "style": "sword", "hp": 30, "run": 3.6,
     "attackEvery": 3.2, "guardChance": 0.12, "fleeBelow": 0.35, "shoutChance": 0.06,
     "leapChance": 0.2, "leap": "jump_attack", "ai": ["light1", "light2", "heavy1"]}

`ai` 是它會用的招式。`spawns` 決定從哪裡、多久出一個、同時最多幾個；`objective` 決定怎樣算贏
（`defeat`、`clear`、`survive`，或沒有終點的 `endless`）。最外層的 `"engage": 2` 限制同時幾個敵人動手。
改完一定再跑一次 `run --bot`，確認 bot 打得贏、不會卡住。

## 5. 改世界

    build/mooso shot mygame/game.json /tmp/top.png --top 80      # 俯視 80 公尺
    build/mooso shot mygame/game.json /tmp/view.png --at 0,0

地形、分區（草原、沙地、雪地…各有自己的天空與霧）、室內隔間（用字元畫平面圖）、營地、燈都在 `world` 裡，
欄位見 `mooso describe world`。世界很大時用 `mooso fly` 量串流有沒有破洞。

## 6. 匯出與部署

### 靜態網頁

    build/mooso export web mygame/game.json out/web
    build/mooso serve out/web --port 8080          # 本機試玩：http://localhost:8080/
    python3 tools/webtest.py http://localhost:8080/ --seconds 20 --out /tmp/web.png

`out/web` 四個檔案，丟到任何靜態主機都能跑。`webtest.py` 在無頭 Chrome 裡自動玩並回報 fps、擊破數、主控台錯誤
（`--mobile` 測手機版面，`--no-bot` 停在開始畫面）。

### Nomen Land 房間

    build/mooso export nomen mygame/game.json out/room
    python3 tools/nomenshell.py out/room --port 8090     # 本機仿房間外框：沙盒 iframe、檢查檔案限制

匯出的資料夾就是房間的內容（前端＋ `server.js` 排行榜）。上傳用 Nomen 的 MCP 工具：
先開**試播房**（`create_living_room` 帶 `trial: true`）、`put_room_files` 上傳、
用 `tools/webtest.py --nomen <測試網址>` 在站上實測，確認沒問題再由擁有者決定上線。細節見 `deploy`。

### Ubuntu 伺服器

    build/mooso export server mygame/game.json out/server --world service
    out/server/mooso-server serve out/server --port 8080

一支靜態連結的執行檔就是整個後端：網頁、世界串流、排行榜；加 `--multiplayer` 匯出就有多人合作。
把 `out/server` 整個資料夾複製到伺服器，用 systemd 啟動，前面放 nginx 或 Caddy 處理 https（匯出的資料夾裡有 `mooso.service` 範例與說明）。

## 7. 擴充引擎

遊戲包做不到的才需要改 C++。每一類要改的地方：

| 想加的東西 | 改哪裡 | 怎麼確認 |
|---|---|---|
| 新服裝、髮型、武器 | `engine/gen/body.cpp`（服裝是距離場的一層；武器在 `props.cpp`） | `mooso character` |
| 新的內建動作、武器風格 | `engine/anim/library.cpp`（動作規格是 JSON 字串） | `mooso motion` |
| 新的姿勢參數、動作寫法 | `engine/anim/rig.h`／`motion.cpp` | `mooso motion` |
| 新的規則（招式效果、飛行物、AI） | `engine/sim/sim.h`／`sim.cpp`，再到 `engine/app/gamedef.cpp` 讀遊戲包欄位 | `tests/tests.cpp` 加測試 |
| 新的地貌、建築、道具 | `engine/world/recipe.cpp`、`engine/gen/props.cpp` | `mooso shot` |
| 新的特效、飛行物外觀 | `engine/app/game.cpp`（`handleEvents`、`drawEntities`） | `mooso run --script` 截圖 |
| HUD、按鍵、觸控 | `platform/web/mooso.js` | `tools/webtest.py` |

規矩：

- 改規則時 `SimDef::toJson`／`fromJson` 要一起改（伺服器靠它拿到規則），而且不能破壞確定性
  ——不讀時間、亂數用 `sim` 自己的。測試會把規則往返一次再比對結果。
- 改完 `engine/` 跑 `scripts/build.sh`（含測試），再跑 `scripts/build-web.sh` 重編 wasm
  （需要 wasi-sdk，用環境變數 `WASI_SDK` 指定位置），然後重新匯出。
- 新欄位要寫進 `docs/`，`mooso describe` 讀的就是這些檔。

## 完整的例子

- `examples/action`：三波敵人的原野戰，內建動作加少量數值。
- `examples/shooter`：室內射擊，手電筒、聚光燈、門。
- `examples/musou`：五位可以換的武將，每人十六招自己寫的動作，用到抓摔、閃到背後、範圍爆發、
  各種飛行物路徑。`game.json` 是 `build.py` 產生的——招式多的時候用腳本產生遊戲包比手寫好維護。
