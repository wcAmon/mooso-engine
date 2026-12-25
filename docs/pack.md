# 遊戲包（game.json）

    {
      "title": "名字", "mode": "action" | "shooter", "seed": 3,
      "world": { … },            # mooso describe world
      "characters": { 名字: { … } },   # mooso describe character
      "motions": { … },          # 選用，mooso describe motion
      "projectiles": [ … ], "archetypes": [ … ], "spawns": [ … ],
      "objective": { … }, "player": { … }, "camera": { … },
      "flashlight": true, "controls": { "keys": { … } }
    }

其他頂層欄位：`tickRate`（規則每秒幾步，預設 30）、`engage`（同時最多幾個敵人圍上來打，預設 4，
其他的在外圈繞）、`bounds`（玩家離原點最遠幾公尺，0＝不限）。

## archetypes：原型（角色的種類）

    {"name": "grunt", "character": "grunt", "style": "sword", "hp": 34, "run": 3.6, …}

| 欄位 | 意思 | 預設 |
|---|---|---|
| `name` | 原型的名字（spawns、player 用它指定） | |
| `character` | 用 `characters` 裡的哪個人物 | 第一個 |
| `style` | 動作風格：sword spear greatsword dual shield bow rifle pistol unarmed | sword |
| `motions` | 用 `motions` 裡的哪一份改寫（見 motion） | 同 style |
| `hero` | true＝玩家可以用的角色 | false |
| `shooter` | true＝用槍（要有 `weapons`） | false |
| `team` | 隊伍；不同隊才會互打 | 玩家 0、其他 1 |
| `hp` | 血量 | 玩家 400、其他 30 |
| `walk` `run` `sprint` `jump` | 速度（m/s）；jump 是起跳速度 | 1.4／6 或 3.4／run×1.45／7.5 |
| `mass` | 越重越不容易被打飛 | 1 |
| `radius` | 身體半徑 | 照人物 |
| `score` | 打倒算幾分（擊破數） | 1 |
| `trail` `trailOn` | 武器殘影的顏色、要不要 | 白、玩家才有 |

只有敵人（非 hero）用得到的：

| 欄位 | 意思 | 預設 |
|---|---|---|
| `sight` | 多遠看得到玩家 | 34 |
| `attackRange` | 多近才出手 | 武器長度+0.7 |
| `attackEvery` | 平均幾秒出手一次 | 2.6 |
| `ai` | 會用哪些招（動作名字的陣列） | 近身 light1、light2；沒有近身招的用 shoot |
| `guardChance` | 被打時舉起防禦的機率 0–1 | 0 |
| `fleeBelow` | 血量比例低於這個就逃 | 0 |
| `shoutChance` | 吆喝的機率 | 0.05 |
| `leapChance` `leap` | 跳起來攻擊的機率、用哪一招 | 0、無 |
| `keepAway` | 遠距敵人想保持的距離 | 0 |

玩家（hero）用的招式表：

- `light`：輕攻擊連段，預設 `["light1" … "light6"]`
- `heavy`：重攻擊。**第 N 下輕攻擊之後按重攻擊，出的是 `heavy` 的第 N+1 招**（沒按輕攻擊直接按＝第 1 招）
- `dash`：衝刺中按攻擊（預設 `dash_attack`）；`jumpAttack`：空中按攻擊（預設 `jump_attack`）；`special`：特殊鍵
- 射擊角色預設 `light: ["melee"]`（槍托）

## moves：改招式的數值

每一招的命中時間、方向、範圍是從動作自己算出來的（動作裡的 `hit` 事件），這裡只改數值：

    "moves": {
      "heavy2": {"damage": 18, "launch": 8.5, "knock": 1},
      "heavy3": {"damage": 12, "next": "heavy4"},
      "heavy4": {"damage": 26, "flags": ["guardBreak", "knockdown"]},
      "light5": {"hits": [{"damage": 8}, {"damage": 14, "knock": 5}]}
    }

| 欄位 | 意思 | 預設 |
|---|---|---|
| `damage` | 傷害 | 玩家 14、敵人 6 |
| `knock` | 打退的速度（m/s） | 2.5 |
| `launch` | 打上天的速度（m/s）；>0 就會浮空 | 0 |
| `reach` | 打得到多遠 | 武器長度+身高×0.3+0.35 |
| `arc` `az` | 扇形幾度寬、中心朝哪（度，正值偏右） | 照動作 |
| `flags` | `guardBreak` 破防、`knockdown` 擊倒、`launch` 浮空、`pull` 拉過來 | 無 |
| `hits` | 一招有好幾下時，每一下各自的數值（陣列，照順序） | |
| `next` | 這招打完再按一次重攻擊接哪一招（做「R R R」這種追加） | |
| `cancel` | 幾秒之後可以接下一招 | 照動作 |
| `armor` | 出招中被打不會中斷的程度 | 0 |
| `projectile` | 這招會放出哪一種子彈 | |
| `shockwave` | true＝每一下都放一道子彈（衝擊波），而不是近身判定 | false |
| `melee` | 有 projectile 時仍然保留近身判定 | false |
| `safe` | `[從, 到]` 秒：這段時間無敵 | |
| `dash` | `[[從, 到, 公尺], …]`：這段時間往前衝多遠（負的往後） | 照動作 |
| `hop` | `[起跳, 落地, 高度]`：出招中跳起來 | |
| `back` | true＝沒推方向時先轉身再出招（來回衝刺用） | false |
| `shots` | 發射器：`[{"t": 秒, "projectile": 名字, "az": 偏幾度, "n": 幾發, "fan": 扇形幾度（360＝一圈）, "pitch": 仰角, "side": 往右偏, "fwd": 往前偏}]` | |
| `grab` | 抓摔：`{"t": [從, 到], "slam": 幾秒摔下, "damage", "reach", "near": 波及傷害, "radius"}`；防禦擋不住 | |
| `warp` | 閃到目標背後：`{"t": 秒, "reach": 找多遠, "cone": 面前幾度, "gap": 離背後多遠, "far": 沒目標時往前多遠}` | |
| `title` `note` | 招式表上顯示的名字與說明 | |

`hits` 每一項還可以寫：`t`（`[從, 到]` 秒；比動作裡的揮擊多出來的項目一定要寫）、
`burst`（半徑幾公尺的範圍爆發，不看方向）、`fwd`（爆發的中心在身前幾公尺）、
`path`（寬幾公尺：從出招的位置到現在的位置，沿路都打到，配 `dash` 用）。
`flags` 另有 `heavy`（打得斷 `armor` 1 的招式）。`armor`：1＝一般攻擊打不斷，2＝什麼都打不斷而且傷害減半。

## projectiles：子彈、箭、衝擊波

    {"name": "bullet", "hitscan": true, "speed": 300, "life": 0.4, "damage": 16, "knock": 1.6, "spread": 0.012}
    {"name": "wave", "speed": 22, "life": 0.7, "radius": 0.9, "damage": 18, "knock": 5, "pierce": 20}

`speed`（m/s）、`gravity`、`life`（秒）、`radius`、`damage`、`knock`、`launch`、`flags`（同上）、
`spread`（散布，弧度）、`pierce`（可以穿過幾個）、`count`（一次幾發）、`hitscan`（true＝瞬間命中）。

進階：`ground`（貼著地面跑）、`height`（離地多高飛）、`tall`（判定往上多高）、
`path`：`"orbit"`（繞著施放者轉 `turns` 圈、半徑 `far`）或 `"boomerang"`（飛到 `far` 再回來）、
`rehit`（同一個人隔幾秒可以再被打一次）、`interval`（`speed` 0 時＝留在原地的區域，每隔幾秒打一次範圍內所有人）、
`blast`：`{"radius", "damage", "knock", "launch", "flags"}`（結束時爆炸）。
外觀：`look`（beam lance crescent arrow knife spikes pillars disc rain phoenix gale）、`size`、`tilt`（度）、`color`。

## weapons：槍（射擊角色）

    "weapons": [{"name": "rifle", "projectile": "bullet", "rate": 9, "mag": 30, "reload": 1.7, "recoil": 1.0, "auto": true}]

`rate` 每秒幾發、`mag` 彈匣、`reload` 換彈秒數、`recoil` 後座力、`auto` 按住連發。

## spawns：敵人從哪裡出來

    {"archetype": "grunt", "at": [0, -26], "radius": 16, "count": 60, "interval": 0.05, "maxAlive": 60}
    {"archetype": "husk", "marker": "1", "count": 3, "interval": 0.5, "start": 4}
    {"archetype": "captain", "wave": 1, "at": [0, -52], "count": 2}

`at` 中心、`radius` 散開的半徑、`count` 總共幾個、`interval` 隔幾秒出一個、`maxAlive` 同時最多幾個、
`start` 開場幾秒後才開始。`marker`：室內地圖上每一個這個數字的位置各出一批（見 world）。
`wave`：第幾波（從 0 起）；前一波全部打倒才會出下一波。

## objective：怎樣算贏

    {"type": "defeat", "goal": 200}        # 擊破數到 goal
    {"type": "clear"}                      # 所有波次的敵人都打倒
    {"type": "survive", "timeLimit": 120}  # 撐過幾秒

    {"type": "endless"}                    # 沒有終點，只計擊破數

玩家血量歸零就輸（除非 `player.revive`）。`defeat` 的 goal 不能大於敵人總數（`mooso check` 會提醒）。

## player、camera、其他

    "player": {"archetype": "general", "at": [0, 0], "yaw": 0}     # 或 "marker": "S"；不寫＝世界的出生點
    "camera": {"mode": "third", "distance": 6.5, "height": 0.95, "fov": 60}
    "camera": {"mode": "first", "fov": 72}
    "camera": {"mode": "shoulder", "distance": 2.7, "side": 0.55, "fov": 68}
    "flashlight": true     # 或 {"power": 26, "range": 28, "spread": 0.62, "color": "#fff1dc"}

`height` 是鏡頭看向玩家身高的幾成（0.67＝胸口，1＝頭頂）。第三人稱另外可以寫（都是選用，不寫就是黏著玩家的鏡頭）：

| 欄位 | 意思 |
|---|---|
| `pitch` | 一開始往下看幾度（預設 12.6；動作遊戲 15–20 看得到比較多地面） |
| `follow` | 鏡頭追上玩家的快慢（每秒；0＝黏著。9 左右：衝出去、被打飛時鏡頭慢半拍，有速度感；跳起來鏡頭只跟一半） |
| `lead` | 鏡頭看向玩家面前幾公尺（0.5 左右，面前的敵人看得比較多） |
| `rushFov` | 衝刺時視角多幾度（7 左右） |

直式螢幕（寬高比小於 0.8）的第三人稱鏡頭會自動把視角放寬到至少 60 度、距離拉遠 12%。
第三人稱時，擋在鏡頭和玩家之間的角色會自動淡掉（不用設定）。
銀槍無雙用的是 `{"distance": 6.3, "height": 0.67, "fov": 46, "pitch": 19, "follow": 9, "lead": 0.5, "rushFov": 7}`。

`player` 另外可以寫：`"revive": true`（血歸零只會倒地，起身後回滿，不會輸）、
`"choices": ["a", "b"]`（可以換的原型；網頁上用數字鍵或開始畫面選，CLI 用 `mooso run --hero 名字`。目前只有單機支援）。
可以選的原型建議寫 `label`（名字）、`role`（一句定位）、`tip`（提示），招式寫 `title`／`note`，網頁會做出選角按鈕與招式表（Tab）；
有 `title` 的重攻擊出招時，畫面下方會顯示「C3　招式名」（C 後面的數字是先打了幾下輕攻擊再按重攻擊）。

原型另有：`regen`／`regenDelay`（幾秒沒挨打後每秒回多少血）、`aimReach`（出招時自動轉向多遠內的敵人）、
`guardNear`（玩家在這個距離內出招就舉盾）、`scare`（附近有大爆發時逃跑的機率）、`armor`（所有招式的預設值）、
`"dash": ""`（關掉衝刺攻擊）。最外層 `"engage": 2` 限制同時幾個敵人出手。

## 操作（預設）

動作：WASD 移動、滑鼠看、左鍵輕攻擊、右鍵重攻擊、空白鍵跳、Shift 衝刺、F 防禦、Q 閃避、E 特殊。
射擊：左鍵開槍、右鍵瞄準、R 換彈、F 近戰、其餘相同。手機有虛擬搖桿與按鈕，也支援手把。
改鍵：`"controls": {"keys": {"KeyC": "heavy", "KeyX": "light"}}`
（動作名：up down left right jump sprint guard dodge special light heavy fire aim reload use）。
`"controls": {"jumpSprint": true}`：移動中按住跳躍鍵＝衝刺，短按才是跳（Shift 可以改派給防禦）。
