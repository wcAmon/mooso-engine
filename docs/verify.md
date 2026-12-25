# 確認做對了

不開視窗、不靠人眼也能檢查：每個指令都會輸出數字，要看畫面的會存成 PNG。

## mooso check game.json [--json]

讀遊戲包、把規則建起來，列出：有哪些人物／原型／招式、敵人總數、玩家出生的位置。
會抓到的問題：欄位寫錯（沒有這種服裝、沒有這個動作…）、出生點在牆裡或世界外面、
目標大於敵人總數、survive 沒有 timeLimit、沒有玩家可以用的原型。
**每次改完都先跑這個。**

## mooso character game.json <人物> out.png

五個角度：正面、斜前、側面、背面、低面數版本。印出三角形數和生成花了多久。
看：比例對不對、服裝有沒有穿模、武器握的位置。

## mooso motion game.json <原型> [動作 out.png]

不寫動作：列出這個原型所有動作的長度和事件（hit、fire、step、cancel 的時間）。
寫動作：畫成連續格。看：揮的方向對不對、腳有沒有滑、收招的姿勢。

## mooso shot game.json out.png [--at x,z] [--yaw 度] [--pitch 度] [--above 公尺] [--top 半徑]

`--top 60`：從正上方看半徑 60 m（上方是北 -Z、右方是東 +X）；在建築裡會把屋頂切掉、換成均勻的光，直接看到隔間。
加 `--dark` 保留場景原本的光，`--roof` 保留屋頂。不加 `--top`：站在那裡平視，看光影和氣氛。
`--tier 0`–`3` 換畫質；輸出會印每格花幾毫秒。

## mooso run game.json --bot [--seconds 60] [--out 資料夾] [--shots 6] [--json]

自動操作跑一場，印出：結果（勝利／失敗／進行中）、擊破數、剩下的血、每格平均與最慢的時間、
場上最多幾個角色、畫了多少三角形。`--out` 存沿途的截圖。
看：玩得通嗎（贏得了嗎、會不會太快死）、每格時間有沒有超過 16 ms。
`--fps 144`：模擬別的螢幕更新率（預設 60）。規則固定每秒 30 步，結果不應該跟著更新率變；不放心就 60 和 144 各跑一次。

`--script 腳本.json`：照腳本操作，用來測特定的招式或路線。

    [{"for": 0.5, "move": [0, 1]},                # 往前走半秒
     {"press": "light"}, {"for": 0.25}, {"press": "light"}, {"for": 0.25}, {"press": "heavy"},
     {"for": 1.0, "shot": "combo.png"}, {"say": "打完第一套"}]

按鍵：light heavy jump guard dodge sprint fire aim reload special use。

## mooso fly game.json [--speed 60] [--from x,z] [--to x,z] [--out 資料夾]

用固定速度直線飛過世界，量串流：每格時間、腳下的地面還沒載入的格數（破洞）、同時在等的節點數。
世界大、分區多的時候用來確認「無縫」。

## 匯出之後：tools/webtest.py

    python3 tools/webtest.py http://127.0.0.1:8080/ --seconds 20 --out shot.png
    python3 tools/webtest.py http://127.0.0.1:8080/ --mobile          # 手機的版面
    python3 tools/webtest.py http://127.0.0.1:8080/ --clients 2       # 兩個人連線
    python3 tools/webtest.py http://127.0.0.1:8080/ --fly 60          # 瀏覽器裡的飛越測試

在無頭 Chrome 裡真的把遊戲跑起來（自動操作），回報 fps、結果、擊破數、有沒有 OpenGL 或頁面錯誤。
需要 Chrome；有顯示卡就用顯示卡，`--software` 用軟體繪圖。失敗時結束碼是 1。

## 這些檢查做不到的

手感、音效好不好聽、真的手機上順不順：要人實際玩。
