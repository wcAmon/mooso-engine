# 給 agent 的說明

## 用這個引擎做遊戲

1. `build/mooso describe` 看總覽；第一次用先讀 `tutorial`，要改引擎先讀 `principles`；其餘主題：pack、character、motion、world、deploy、verify。
2. `build/mooso new <資料夾> --template action|shooter`，然後只改那個 `game.json`。
3. 每次改完：`build/mooso check game.json`。有警告就先處理。
4. 看得到才算數：人物用 `character`、招式用 `motion`、地圖用 `shot --top`、整場用 `run --bot --out`。把輸出的 PNG 打開來看。
5. 匯出後用 `tools/webtest.py` 在瀏覽器裡再跑一次；Nomen 的包先用 `tools/nomenshell.py`。
6. 不要重製既有的特定遊戲（名字、角色、關卡、外觀）；同類型、同機制的原創遊戲可以。

沒有顯示卡的機器：`check`、`bake`、`export`、`serve` 都能用（`mooso-server` 也有這些）；
`character`、`motion`、`shot`、`run`、`fly` 需要 EGL（有顯示卡，或 Mesa 的軟體繪圖）。

## 改引擎本身

- `scripts/build.sh` 建置並跑測試；測試在 `tests/tests.cpp`，改了規則、編碼、生成器就要加。
- `engine/` 是原生和瀏覽器共用的：改完要 `scripts/build-web.sh` 重編 `runtime/web/mooso.wasm`，再重新匯出。
- 規則（`engine/sim`）必須確定：不能用時間、亂數要用規則自己的種子、浮點運算不能依賴平台
  （編譯選項已經關掉 `-ffp-contract`）。伺服器和瀏覽器要算出一樣的結果。
- 新增遊戲包的欄位：解析在 `engine/app/gamedef.cpp`（規則）、`engine/world/recipe.cpp`（世界）、
  `engine/gen/body.cpp`／`props.cpp`（人物、道具）、`engine/anim/motion.cpp`（動作）；同時更新 `docs/`。
- 註解和訊息用繁體中文，識別字用英文。
- Nomen Land 房間的限制（沙盒、CSP、檔案種類與大小）寫在 `tools/nomenshell.py` 的檢查裡；平台的規定以它的線上指南為準。
