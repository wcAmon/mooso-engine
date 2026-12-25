# 人物（characters）

人物是從參數長出來的：先長身體，再一層一層穿上服裝，最後算出表面、自動綁到 24 根骨頭上。

    "general": {
      "detail": 2,
      "body": {"height": 1.82, "build": 0.6, "shoulders": 1.08},
      "skin": "#d9b596",
      "hair": {"style": "topknot", "color": "#1b1512"},
      "face": {"eye": "#2b1d14", "brow": "#1d1612", "lips": "#8a4a42"},
      "outfit": [
        {"type": "robe", "color": "#ecebe6", "trim": "#c8a24a", "length": 0.8, "sleeve": "long"},
        {"type": "cuirass", "color": "#c3cbd4"}, {"type": "boots", "height": 0.55},
        {"type": "cape", "color": "#f2f0ea", "lining": "#9c2b22", "length": 0.5}],
      "weapons": [{"type": "spear", "length": 2.5}]
    }

看結果：`mooso character game.json general out.png`（正面、斜前、側面、背面、低面數版本）。

## detail

0＝雜兵（約 3 千個三角形，沒有五官）、1＝一般（有五官）、2＝主角（最細，生成約 1 秒）。
每個人物另外自動產生兩個省面數的版本，遠的時候換上。一場幾十上百個的角色用 0。

## body

| 欄位 | 範圍 | 意思 |
|---|---|---|
| `height` | 0.8–3.0 | 身高（公尺） |
| `build` | 0–1 | 0 纖細、0.5 一般、1 壯碩 |
| `shoulders` | 0.7–1.5 | 肩寬倍率 |
| `hips` | 0.7–1.4 | 臀寬倍率 |
| `legs` `arms` | 0.8–1.2／1.25 | 腿長、手長倍率 |
| `head` | 0.8–1.6 | 頭的大小（大一點比較卡通） |
| `female` | 0–1 | 身形偏女性的程度 |
| `belly` | 0–1 | 肚子 |

## hair

`style`：short topknot bun ponytail long braid spiky bob bald；`color`。

## outfit：一件一件穿，寫在後面的蓋在外面

每一件共用的欄位：`color`、`trim`（滾邊的顏色）、`trimWidth`、`material`、`rough`（0 亮–1 霧）、
`metal`（0–1）、`thick`（厚度）、`side`（`"L"`／`"R"`／`"both"`：只穿一邊）。
`material`：cloth silk leather steel gold chain rust gloss hair skin（決定質感與反光）。

| type | 是什麼 | 自己的欄位 |
|---|---|---|
| `shirt` `top` | 上衣 | `sleeve`: long／short／none、`sleeveLength`、`length` |
| `tunic` | 長版上衣，下襬蓋到大腿 | `sleeve`、`length`（下襬 0–1） |
| `vest` | 背心（預設皮革） | `length` |
| `bodysuit` | 緊身連身衣（脖子到腳踝） | |
| `robe` | 長袍 | `sleeve`、`sleeveFlare`、`length`、`width` |
| `pants` | 長褲 | `length`: long／knee／short、`flare` |
| `shorts` | 短褲 | `length` |
| `skirt` | 裙子 | `length`、`width` |
| `boots` `shoes` | 靴子、鞋 | boots：`height`（靴筒 0–1） |
| `gloves` | 手套 | `length` |
| `cuirass` | 胸甲 | `length` |
| `chainmail` | 鎖子甲 | `sleeve`、`neckline`、`skirt` |
| `pauldrons` | 肩甲 | `size` |
| `bracers` `greaves` `tassets` | 護臂、護脛、腿甲 | tassets：`length` |
| `belt` `sash` | 腰帶、腰巾 | |
| `helmet` | 頭盔 | `open`（露臉）、`depth`、`crest`（盔纓顏色）、`horns` |
| `hood` | 兜帽 | `mask`（連口鼻一起遮） |
| `mask` `headband` `scarf` `collar` | 面罩、頭帶、圍巾、領子 | |
| `wraps` | 綁帶 | `on`: arms／legs |
| `cape` | 披風（會飄） | `length`、`lining`（內裡顏色） |
| `quiver` | 箭袋 | |
| `layer` | 自己指定蓋哪裡 | `cover`: {部位: [從, 到]}、`flare` |

`layer` 的部位：head neck chest waist pelvis shoulder upperArm foreArm hand thigh shin foot；
`[從, 到]` 是沿著那一段的比例（0 靠身體這端、1 靠末端）。例：只蓋住上臂的下半截 `{"upperArm": [0.5, 1]}`。

沒穿上衣或褲子的話，引擎會自動補一件貼身的基本布料。

## weapons

    "weapons": [{"type": "sword", "length": 1.0}, {"type": "shield", "hand": "L"}]

`hand`：`"R"`（預設）或 `"L"`。第一把右手武器決定攻擊距離。武器要和原型的 `style` 配得上
（dual 要左右各一把、shield 要左手拿盾、bow 用左手拿弓）。

| type | 欄位（預設） |
|---|---|
| `spear` | `length` 2.5、`blade` 0.34、`tassel` true |
| `sword` `greatsword` `katana` | `length`、`width`、`curve`、`guard`: cross／round、`rough` |
| `dagger` | `length` 0.32、`reverse`（反手握） |
| `bow` | `length` 1.35、`bend` |
| `shield` | `radius` 0.36、`fold`（折疊盾） |
| `axe` `staff` | `length`；staff 可加 `orb`（發光顏色） |
| `rifle` `pistol` `smg` `shotgun` | `length`、`color`、`accent`、`light`（槍燈顏色） |

顏色欄位：`metal`、`wood`、`color`、`trim`（每種武器用到的不一樣，不寫就用預設）。
