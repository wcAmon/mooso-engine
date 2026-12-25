# 動作鍛造（forge）：用 Kimodo 補上自然的全身動作

程序化動作是**編排**：什麼時候出手、武器走哪條路、人往哪裡移動、哪一格打得到。這些是玩法，由 `game.json` 決定。
但只靠規則算出來的身體比較僵：重心、步法、腰和肩怎麼跟、空著的手怎麼擺，真人做起來不是那樣。

`mooso forge` 在算力夠的機器上，用 Kimodo（NVIDIA 的文字→動作擴散模型，SOMA 30 關節骨架）替每一段動作
生成自然的全身姿勢，再把握著武器的手貼回編排的位置。結果寫在遊戲包旁邊的 `forge.json`：

- 武器的路線、位移、打擊判定和程序化那一份**完全一樣**，手感不變，變的是身體。
- 執行期只是查表與混合，瀏覽器和伺服器都不需要 Kimodo；刪掉 `forge.json` 就回到純程序化。
- 引擎的骨架本來就和 SOMA 對得起來（見 `character`），所以任何體型、任何 `form` 的人物都能用同一份鍛造結果。

## 需要什麼

1. 建好的 kimodo.cpp 與它的模型檔（`models/kimodo-soma-rp-v1.1-f32.gguf`、文字編碼器 `Llama-3-Kimodo-Q8_0.gguf`）。
2. 工作程式：`scripts/build-kimodo.sh <kimodo.cpp 的資料夾>` → `build/mooso-kimodo`（需要 g++ 14 以上）。
   引擎本體不連結 Kimodo；只有這支工作程式會用到它。
3. 一張支援 Vulkan 的顯示卡。文字編碼器預設跑在 CPU（放顯示卡要 8 GB 顯存：`--text gpu`）。

kimodo.cpp 的位置用 `--kimodo <資料夾>` 或環境變數 `KIMODO_DIR` 指定。

## 怎麼用

    mooso forge mygame/game.json --list                 # 會做哪些動作、給 Kimodo 的英文描述、各幾格；不跑模型
    mooso forge mygame/game.json --gpu 1                # 全部鍛造（--gpu：Vulkan 的第幾張顯示卡）
    mooso forge mygame/game.json --set spear --clip c3,c4   # 只做某個動作庫／某幾段
    mooso forge mygame/game.json --keep /tmp/fg         # 把模型的原始輸出留著：之後只改後處理的設定就不用重跑模型
    mooso forge mygame/game.json --force                # 已經做過的也重做
    mooso forge mygame/game.json --opt maxSpeed=8,seeds=6 --clip c6   # 臨時改設定試試看

一段動作試 4 個種子，RTX 3060 上大約 20 秒；`examples/musou` 的 215 段全部做一次約一個多小時，`forge.json` 約 1.5 MB。
動作規格沒改過的不會重做（每一段記著規格的雜湊），所以平常改完招式只要再跑一次，只會補做改到的那幾段。

之後 `mooso motion`／`run`／`export` 會自動用鍛造過的動作。對照：

    mooso motion game.json spear c3 forged.png          # 鍛造過的
    mooso motion game.json spear c3 proc.png --proc     # 純程序化

## 哪些動作會被鍛造

有英文描述的才做。大部分的描述是引擎**自動寫的**：

- `strokes`（攻擊）：每一下揮、刺、轉身各換成一句，接成一段
  （例如「swings the spear from the upper right down to the lower left, then thrusts it forward, then returns to a ready stance.」）。
- `gait`／`idle`：照速度與方向寫（「runs forward at a steady pace.」「steps sideways to the left, facing forward.」）。
- `keys`：照動作的名字認（受擊、防禦、閃避、吆喝、拉弓…）。認不出來的就沒有描述，維持程序化；
  跳躍、落地、浮空、倒地這類由規則控制位置的動作也一樣。

主詞由引擎照武器風格補上（例如「A person holding a long spear with both hands 」）。
`mooso forge --list` 會印出每一段實際送給 Kimodo 的整句話，以及哪些動作沒有描述。

自動寫的不夠好、或那一段沒有描述時，自己寫：

    "c3": {"strokes": [...], "kimodo": {"does": "spins @R in wide circles left and right, then sweeps it all the way around"}}
    "taunt": {"keys": [...], "kimodo": {"prompt": "A person raises a sword overhead and shouts."}}

- `does`：**只寫動作**，主詞照樣由引擎補；`@R`／`@L`／`@B` 會換成右手、左手、雙手拿的東西（「the spear」「the left hand」…）。
- `prompt`：自己寫完整的一句，引擎不加任何字。

描述要寫「身體在做什麼」，用現在式、一句話；不要寫特效、感覺或鏡頭。

## 設定（`"kimodo": {…}`）

可以寫在單一動作上，或寫在動作庫上（`"motions": {"spear": {"kimodo": {…}, "clips": {…}}}`）當成這一庫的預設。

| 欄位 | 預設 | 意思 |
|---|---|---|
| `seeds` | 4 | 試幾個種子，留分數最好的 |
| `steps` | 50 | 擴散步數 |
| `stretch` | 自動 | 放慢幾倍生成。Kimodo 學的是真人的速度：太快的招式先放慢生成（短的放慢到約 1.4 秒，最多 2 倍），再壓回原本的長度 |
| `maxSpeed` | 6 | 給模型的根路線最快每秒幾公尺。一閃而過的位移（0.2 秒衝七公尺）真人做不到，硬要模型跟，整個人會落在後面好幾公尺；超過的部分不叫它跑，身體做的是「蹬出去一大步」，遊戲裡照樣瞬間移動那麼遠。0＝不限 |
| `loop` | auto | 循環動作的做法：`natural` 只給等速的路線，讓模型自己走／跑，再截出最像一圈的那一段；`keyed` 每一圈的邊界釘住程序化的姿勢。auto：會移動的用 natural，原地的用 keyed |
| `arms` | auto | `auto`：握著東西的手照編排、空手用 Kimodo 的；`all`：兩隻手都照編排；`free`：兩隻手都用 Kimodo 的 |
| `keyEvery` | 自動 | 每幾格約束一次骨盆與手 |
| `pull` `rootPull` | 0／自動 | 每一步把預測往約束拉多少（0＝只靠引導） |
| `text` `constraint` | 2／2 | 文字、約束的引導強度 |
| `pre` `post` | 自動 | 前後多生成幾格，讓模型有「從架式開始、回到架式」的前後文 |
| `cycles` | 自動 | 循環動作一次生成幾圈（取中間那一圈） |
| `feet` | true | 貼地、把踩住的腳鎖在原地 |
| `look` `lookPull` `pitch` | true／0.75／[-9, 14] | 抬頭看前方、強度、頭的俯仰範圍（度） |

## 流程（原理）

1. **寫約束**：在生成用的時間軸上取樣程序化動作，換成 SOMA 骨架的姿勢：頭尾各一格全身姿勢（從哪個架式出發、
   收在哪個架式），中間每隔幾格約束骨盆的位置與朝向、握著東西的手（手腕位置、手掌方向）。
2. **取樣**：工作程式照文字與約束取樣，一段動作試幾個種子。
3. **後處理**：重定向回引擎骨架（位移照腿長的比例換算，步伐才會和腿一樣長）→ 貼地、鎖腳 → 抬頭看前方
   → 握著東西的手用反向運動學貼回編排的位置（另一隻手先沿著握把滑，還是搆不到才挪武器）→ 循環動作把頭尾接起來 → 評分。

## 看數字

每一段會印一行（格式；數字是示意）：

    spear  c3   種子 2　手 4.1 公分（關鍵格 2.3）　骨盆 6.0　滑步 0.31　抖動 3.2　搆不到 0.0　挪武器 1.4　離根 16.5 公分

| 欄位 | 意思 | 大概多少算正常（經驗值） |
|---|---|---|
| 手、關鍵格 | 模型的手離編排的位置多遠（貼回去之前）；越小表示模型本來就做對了 | 15 公分以內 |
| 骨盆 | 骨盆離編排的路線多遠 | 15 公分以內 |
| 滑步 | 踩在地上的腳滑了多少 | 1 以下 |
| 抖動 | 姿勢的加加速度 | 個位數到十幾 |
| 搆不到 | 手貼回武器時還差多遠 | 0 |
| 挪武器 | 為了讓手搆得到，把武器挪了多遠 | 幾公分；超過 20 表示這一招的姿勢和編排衝突 |
| 離根 | 身體離角色的位置（規則認定的位置）最遠多少 | 30 公分以內；上百表示模型沒跟上位移（調 `maxSpeed` 或 `stretch`） |

數字很差的那一段：先用 `mooso motion` 看圖，再改描述（最有效）、調上面的設定、或乾脆把那一段的描述拿掉維持程序化。

`mooso check` 會回報鍛造的狀態：

    鍛造的全身動作（forge.json）：215 段可用、0 段過期、35 段沒有鍛造（用程序化動作）

「過期」＝動作規格改過、雜湊對不上；那幾段執行時會自動退回程序化動作，重跑 `mooso forge` 就會補做。

## 出處

Kimodo 與 SOMA 骨架是 NVIDIA 的；工作程式（`tools/kimodo/mooso_kimodo.cpp`）連結 kimodo.cpp 來取樣，
約束的寫法沿用「銀槍無雙」原本的離線流程。引擎這一側（`engine/anim/kimodo.cpp`、`cli/forge.cpp`）是純 C++、沒有相依。
