# mooso：給 agent 用的動作／射擊遊戲引擎

一個遊戲就是一個檔案：`game.json`（遊戲包）。裡面用參數描述人物、動作、世界和規則，
引擎把它們「長」出來：不讀模型檔、貼圖或動作檔。

## 做一個遊戲的流程

    mooso new mygame --template action      # 或 shooter；得到 mygame/game.json
    （改 mygame/game.json）
    mooso check mygame/game.json            # 寫錯的地方、要注意的地方
    mooso character mygame/game.json hero /tmp/hero.png      # 看人物
    mooso prop mygame/models/gate.json /tmp/gate.png         # 看一個道具或自己組的物件
    mooso motion mygame/game.json hero light1 /tmp/l1.png    # 看一段動作
    mooso shot mygame/game.json /tmp/world.png --top 60      # 看地圖（俯視）
    mooso run mygame/game.json --bot --seconds 60 --out /tmp/run   # 自動玩一場
    mooso forge mygame/game.json                             # （有 Kimodo 的機器）把動作鍛造成自然的全身動作
    mooso export web mygame/game.json out/web                # 匯出

每一步都有圖或數字可以看，不需要開視窗。改完一定要 `check` 和 `run --bot`。
繪圖的指令加 `--gpu <顯示卡名稱的一部分>` 指定顯示卡（例如 `--gpu 3060`）；沒有顯示卡會用軟體繪圖，慢但結果相同。

## 主題（mooso describe <主題>）

- `tutorial`   開發教學：從零做出一個遊戲、匯出部署、擴充引擎
- `principles` 原理：人物、動作、世界、規則、繪圖、連線各自怎麼運作
- `pack`       遊戲包的全部欄位：原型、招式、子彈、出生點、目標、鏡頭
- `character`  人物與人形：身材、服裝、頭髮、五官、武器；機關人、魔像、木偶、骷髏（`form`）
- `prop`       道具與場景物件：內建種類、用形狀加修改器自己組（物件配方）、遠近版本
- `motion`     動作：內建的九種風格、自己寫招式
- `forge`      動作鍛造：用 Kimodo 把程序化動作補成自然的全身動作
- `world`      世界：地形、分區、室內隔間、營地、戰場、擺設、燈、倒影
- `deploy`     匯出：靜態網頁、Nomen Land 房間、Ubuntu 伺服器；世界串流；多人
- `verify`     怎麼確認做對了：每個檢查指令的用法與看法

## 單位與方向

公尺、秒、度。Y 朝上，角色面向 -Z，右手邊是 +X。地圖座標寫成 `[x, z]`。
方向角 yaw：0 面向 -Z（北），90 面向 +X（東）。顏色寫成 `"#rrggbb"`。

## 兩種玩法

`"mode": "action"`：近身連段（輕攻擊接重攻擊變招）、防禦、閃避、浮空、破防，一個人打一大群。
`"mode": "shooter"`：第一人稱或過肩視角，開槍、瞄準、換彈，敵人近身或遠距。
兩種用的是同一套規則，差別只在原型的設定（`"shooter": true`、`weapons`）和鏡頭。
