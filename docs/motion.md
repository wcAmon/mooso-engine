# 動作（motions）

動作不是錄的，是算的。每個原型挑一種風格（`style`），就有一整套動作可以用：
走、跑、跳、防禦、受擊、倒地、起身，加上那種武器的招式。

    mooso motion game.json <原型>                    # 列出這個原型所有的動作與長度
    mooso motion game.json <原型> <動作> out.png     # 畫成連續格來看

這一頁講的是**程序化動作**：出手的時間、武器的路線、位移、判定都由它決定。
有顯示卡和 Kimodo 的機器可以再用 `mooso forge` 替每一段補上自然的全身姿勢（重心、步法、腰與肩），
武器的路線與判定不變；見 `forge`。有鍛造結果時 `mooso motion` 畫的是鍛造過的，加 `--proc` 畫這一頁寫的原本那一份。

| style | 武器 | 招式 |
|---|---|---|
| `sword` `spear` `greatsword` | 單手劍、長槍、大劍（比較慢） | light1–6、heavy1–4、dash_attack、jump_attack |
| `dual` | 雙手各一把 | 同上，左右手輪流 |
| `shield` | 劍＋盾 | 同上，多 bash（盾擊） |
| `bow` | 弓 | aim、shoot、shoot_fast、shoot_up、kick（近身踢開） |
| `rifle` `pistol` | 槍 | aim、aim_walk／back／left／right、fire、reload、melee（槍托） |
| `unarmed` | 空手（也適合怪物） | light1–3、heavy1–2 |

## 改寫或新增動作

在遊戲包的頂層加 `motions`，鍵是風格的名字（或原型的 `"motions": "名字"` 指定的那一份）。
同名的動作會蓋掉內建的，新的名字就是新增：

    "motions": {
      "spear": {
        "poses": {"high": {"base": "spear", "set": {"armR.el": 60, "wEl": 70}}},
        "clips": [
          {"name": "heavy1", "base": "spear", "strokes": [{"from": [40, -75], "to": [-10, 115], "power": 1.3}], "recover": 0.36},
          {"name": "taunt", "base": "spear", "keys": [{"t": 0}, {"t": 0.3, "pose": "high"}, {"t": 0.9, "pose": "spear"}]}
        ]
      }
    }

新增的招式要寫進原型的 `light`／`heavy`／`ai`／`special` 才會用到。

## 三種寫法

### strokes：揮擊（最常用，攻擊招式用這個）

一招由一下或好幾下組成，每一下只要說武器從哪裡揮到哪裡。方向寫成 `[az, el]`（度）：
az 正值是角色的右邊，el 正值是上面；`[0, 0]` 正前方、`[90, 0]` 右邊、`[0, 90]` 頭頂。
el 可以超過 90（`[10, 150]`＝舉過頭頂再往後），這樣劈下來的弧線才會經過頭頂。

    {"from": [75, 60], "to": [-85, -40], "lunge": 0.22}        # 右上劈到左下，往前踏 0.22 個身高
    {"thrust": [0, 0], "lunge": 0.55, "windup": 0.16}           # 往正前方突刺
    {"spin": 360, "swing": 0.3}                                 # 整個人轉一圈橫掃

| 欄位 | 意思 | 預設 |
|---|---|---|
| `from` `to` | 揮擊的起點和終點方向 | |
| `thrust` | 突刺的方向（代替 from/to） | |
| `spin` | 轉身幾度（代替 from/to） | |
| `hand` | `"R"`、`"L"`、`"both"` | R |
| `windup` `swing` `hold` | 蓄力、揮出、停頓各幾秒 | 0.14、0.11、0.07 |
| `lunge` `side` `hop` | 往前踏、往旁邊、跳起來多少（身高的倍數） | 0 |
| `turn` | 這一下身體轉幾度 | 0 |
| `power` | 力道（影響身體扭轉與下沉的幅度） | 1 |

整招的欄位：`recover`（收招秒數）、`cancel`（收招進行到多少比例可以接下一招，預設 0.85）、
`rate`（整招加速或放慢）、`stepTime`、`mirror`（左右對調）。
命中判定會自動放在每一下揮出的那段時間、朝著揮擊掃過的方向。

### keys：關鍵姿勢

    {"name": "jump", "feet": "free", "base": "spear", "keys": [
       {"t": 0}, {"t": 0.07, "set": {"hipY": -0.14, "lean": 18}}, {"t": 0.2, "set": {"hipY": 0, "legL.y": 0.1}}]}

每個關鍵格：`t`（秒）、`pose`（換成哪個姿勢）、`set`（再改哪些數字）、`mirror`、`stop`。
`"feet": "plant"`（預設）腳會自己踩穩、重心移太多時自己跨步；`"free"` 腳照你寫的走（跳躍、倒地）。
`events`：`[{"t": 0.2, "type": "hit", "until": 0.3, "v": [0, 方向, 扇形寬]}]`、`fire`、`step`、`cancel`。

### gait／idle：走跑與站立

    {"name": "run", "type": "gait", "base": "spear", "speed": 3.0, "cadence": 3.1}
    {"name": "idle", "type": "idle", "base": "spear"}

gait：`speed`（每秒幾個身高）、`cadence`（每秒幾步）、`direction`（0 前、90 右、180 後、-90 左）、
`lean`、`lift`、`bounce`、`armSwing`、`hipTurn`、`crouch`。idle：`duration`、`amount`、`set`。

## 姿勢的數字（set 可以改的）

和身材無關（長度以身高為單位、角度用度），同一個動作可以套在任何體型上。

- 整個人：`rootFwd` `rootSide` `rootUp` `rootYaw`（位移，會真的移動角色）
- 髖：`hipX` `hipY` `hipZ` `hipYaw` `hipPitch` `hipRoll`；上半身：`twist` `lean` `side`；頭：`lookYaw` `lookPitch`
- 腳：`legL.x/.y/.z`（腳踝相對站姿的位置）、`legL.yaw` `legL.pitch` `legL.knee`；`legR.*` 同
- 手：`armL.az` `armL.el`（手相對肩膀的方向）、`armL.reach`（伸出 0–1）、`armL.elbow` `armL.roll`；`armR.*` 同
- 武器：`weapon`（0 不管、1 刀身指向、2 槍口指向）、`wAz` `wEl` `wRoll`；左手的 `weapon2` `w2Az` `w2El` `w2Roll`
- `offhand`（1＝左手也握在右手武器上、-1＝右手握左手武器，拉弓）、`offDist`、
  `cape`（披風被風掀起幾度，從鉛直線算起；實際畫出來的角度引擎會再調整，不讓披風穿進身體，見 `docs/character.md`）

內建姿勢：stand ready sword spear greatsword dual bow bow_draw shield guard rifle rifle_aim pistol pistol_aim crouch down。

## 引擎會用到的動作名字

idle walk run sprint walk_back strafe_l strafe_r jump fall land guard guard_hit guard_break
hit stagger air_hit knockdown down getup death dodge dodge_back shout aim aim_walk aim_back aim_left aim_right fire reload。
少了哪一個，那個狀態就用最接近的代替。
