# 人物與人形（characters）

人物是從參數長出來的，沒有模型檔。骨架是 24 根骨頭，和 Kimodo 的 SOMA 骨架對得起來，
所以同一個人物可以直接套程序化動作，也可以套 Kimodo 鍛造的全身動作（見 `forge`）。
身體照這副骨架與身材參數長出來，有兩種長法：

- **人**（預設）：低面數的樣板身體 → 一層一層穿上服裝 → 細分 → 烘遮蔽 → 頭髮、五官 → 武器。
- **人形**（`form`）：同一副骨架，身體換成一塊一塊的剛體零件：機關人、魔像、木偶、骷髏。

    "general": {
      "detail": 2,
      "body": {"height": 1.82, "build": 0.6, "shoulders": 1.08},
      "skin": "#d9b596",
      "hair": {"style": "topknot", "color": "#1b1512"},
      "face": {"eye": "#2b1d14", "brow": "#1d1612", "lips": "#8a4a42", "beard": "short"},
      "outfit": [
        {"type": "robe", "color": "#ecebe6", "trim": "#c8a24a", "length": 0.8, "sleeve": "long"},
        {"type": "cuirass", "color": "#c3cbd4"}, {"type": "boots", "height": 0.55},
        {"type": "cape", "color": "#f2f0ea", "lining": "#9c2b22", "length": 0.5}],
      "weapons": [{"type": "spear", "length": 2.5}]
    }

看結果：

    mooso character game.json general out.png              # 正面、斜前、側面、背面＋中、遠距離的版本
    mooso character game.json general face.png --view face # 臉的特寫
    mooso character hero.json x out.png --obj hero.obj     # 第一個參數也可以是單獨一份人物規格；--obj 匯出網格

指令會印出身高、三級的三角形數、生成時間。寫錯的欄位會直接說哪裡錯、可以用哪些值。

## detail：細緻度

同一份規格可以用不同的細緻度生成：控制網格細分幾次就是幾級。瀏覽器裡用省的，算力夠的機器用高的。

| detail | 用途 | 參考（穿長袍、胸甲、披風的武將） |
|---|---|---|
| 0 | 雜兵、群眾。沒有五官，不細分 | 約 4 千個三角形，0.1 秒 |
| 1 | 一般角色。有五官，細分一次 | 約 1.8 萬，0.2 秒 |
| 2 | 主角（建議值），細分兩次 | 約 7 萬，0.2 秒 |
| 3 | 特寫、展示用：細分三次、遮蔽取樣更多 | 約 27 萬，0.4 秒 |

每個人物另外自動產生中距離、遠距離兩個省面數的版本，遊戲裡照距離換上。一場幾十上百個的角色用 0。

## body：身材

| 欄位 | 範圍 | 意思 |
|---|---|---|
| `height` | 0.5–4.0 | 身高（公尺）。小妖精到巨人都用同一套動作 |
| `build` | 0–1 | 0 纖細、0.5 一般、1 壯碩 |
| `shoulders` | 0.7–1.5 | 肩寬倍率 |
| `hips` | 0.7–1.4 | 臀寬倍率 |
| `legs` `arms` | 0.7–1.3／1.4 | 腿長、手長倍率 |
| `head` | 0.7–2.0 | 頭的大小（大一點比較卡通） |
| `limbs` | 0.5–2.0 | 四肢的粗細 |
| `hands` | 0.6–2.0 | 手掌的大小 |
| `female` | 0–1 | 身形偏女性的程度 |
| `belly` | 0–1 | 肚子 |
| `child` `elder` | 0–1 | 偏小孩（頭大、四肢短）、偏老人（駝背、縮） |

## skin、hair、face

`skin`：膚色。`hair`：`style`（short topknot bun ponytail long braid spiky bob bald none）、`color`、
`bangs`（要不要瀏海；long 和 bob 預設有）。

`face`（detail 0 不做五官）：

| 欄位 | 意思 |
|---|---|
| `eye` `brow` `lips` | 眼珠、眉毛、嘴唇的顏色 |
| `eyeSize` `eyeSpacing` | 眼睛大小、兩眼距離的倍率（預設 1） |
| `fierce` | 0–1，眉眼兇的程度（預設 0.4） |
| `jaw` | 0–1，下巴寬（預設照 `female` 決定） |
| `beard` `beardColor` | `mustache`（八字鬍）、`short`（短鬚）、`full`（長鬚） |
| `ears` | `pointed`（尖耳）、`long`（長耳） |
| `horns` | 角的長度（頭高的倍數，例如 0.5）；`hornColor`、`hornCurve`、`hornWidth` |
| `tusks` | 獠牙的長度；`tuskColor` |
| `glow` `glowPower` | 眼睛換成發光的（顏色、亮度） |

人物最外層另外兩個開關：`"features": false` 不做五官；`"underwear": false` 不自動補貼身布料（見下面）。

獸人、鬼、精靈這類「長得不像人的人」，不需要 `form`：用膚色加上耳朵、角、獠牙就可以。

    "oni": {"body": {"height": 2.1, "build": 1, "shoulders": 1.25}, "skin": "#a8372c", "underwear": false,
            "face": {"horns": 0.5, "tusks": 0.25, "glow": "#ffd24a", "fierce": 1}, "hair": {"style": "long", "color": "#f2efe6"},
            "outfit": [{"type": "pants"}, {"type": "sash", "color": "#3a2a55"}], "weapons": [{"type": "axe", "length": 1.3}]}

## outfit：一件一件穿，寫在後面的蓋在外面

服裝不是另外的模型，而是「身體的哪一段往外推一層」，所以怎麼動都不會穿幫。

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

沒穿上衣或褲子的話，引擎會自動補一件貼身的基本布料；要真的裸著上身就寫 `"underwear": false`。

### 會垂下來的布：下襬與披風

`robe`、`skirt`、`tunic` 的下襬、鎖子甲的 `skirt`、`tassets`（裙甲）不是黏在腿上的，也不用寫任何設定——
引擎替這個人物配一組下襬骨頭（左、右、正中間三條，各分前片後片、上下兩節），每一格由腿的姿勢直接算出來：

- 前片被往前的腿推著走，後片被往後的腿推著走；沒被腿推到的那一片照重力垂著（上身前傾時下襬仍然是垂直的）。
- 膝蓋以下是另一節：小腿往後踢的時候後片被小腿頂起來，腳從下襬底下露出來；抬膝的時候前片搭在膝蓋上往下垂。
- 躺下、翻滾的時候改成跟著骨盆，布不會穿過身體。

`cape` 掛在上背，動作只給「被風掀起幾度」（動作參數 `cape`，跑起來、出招時引擎會自己加）。實際的角度每一格重算：
掀起的角度從鉛直線算起（上身前傾時披風已經跟著背斜了，不會再多掀一次），而且至少掀到不穿進臀部、
往後擺的腿和下襬。

這些都是從姿勢直接算的，沒有模擬、沒有狀態：同一個姿勢永遠得到同一個結果，鍛造（Kimodo）的動作和程序化的動作都適用。
要檢查就用 `mooso motion <game.json> <原型> run out.png --yaw 150` 從背後看一段跑步。

## form：人形（機關人、魔像、木偶、骷髏）

    "golem":  {"detail": 1, "body": {"height": 2.7, "build": 1}, "form": {"type": "automaton", "style": "block", "glow": "#ffa63a"},
               "weapons": [{"type": "greatsword", "length": 2.0}]}
    "bones":  {"detail": 0, "form": "skeleton", "outfit": [{"type": "helmet", "material": "rust"}],
               "weapons": [{"type": "sword"}]}

`form` 可以只寫種類的名字，或寫成物件加上選項。人形和人用的是**同一副骨架、同一套 `body` 參數**：

- 身高、肩寬、腿長、壯瘦都照 `body` 走，所以 0.6 公尺的木偶到 4 公尺的魔像只是改數字。
- 所有動作（九種武器風格、自己寫的招式、Kimodo 鍛造的）都能直接用，不需要另外調。
- 可以照樣穿 `outfit`（頭盔、披風、肩甲、腰巾…）、拿 `weapons`。人形預設沒有頭髮、沒有五官、不補貼身布料。
- 每一塊零件只跟著一根骨頭動（剛體），關節處是球或軸，所以怎麼彎都不會扭曲。

| type | style | 長相 | 預設 |
|---|---|---|---|
| `automaton` | `plate`（預設） | 板甲機關人：鋼板、金邊、發光的眼帶與胸口核心、盔脊 | 鋼 `#8f97a3`、邊 `#c8a24a`、光 `#7fd8ff` |
| `automaton` | `block` | 方塊魔像：一塊塊風化的石頭，兩個方形的發光眼 | 石 `#85817a`、光 `#ffa63a`、`bulk` 1.15 |
| `automaton` | `doll` | 木偶：車出來的圓木零件、球形關節 | 木 `#c49a66`、深色 `#8a5c36` |
| `skeleton` | | 骷髏：頭骨、脊椎、肋骨、骨盆、四肢的長骨與指骨 | 骨 `#d6c9aa` |

選項（都可以不寫）：

| 欄位 | 意思 |
|---|---|
| `color` `accent` `joint` | 本體、邊飾、關節的顏色 |
| `material` `accentMaterial` | 本體、邊飾的材質（steel gold rust stone wood plain …） |
| `glow` `glowPower` | 發光的顏色（寫 `false` 就不發光）、亮度 0–16 |
| `bulk` | 0.6–1.6，整體的粗細 |
| `wear` `dirt` | 0–1，邊角磨損、縫裡的髒污 |
| `crest` | plate：要不要盔脊 |
| `seed` | 磨損與髒污的花樣 |

面數參考（detail 2 的近／中／遠，不含武器）：plate 1.1 萬／3.6 千／1.7 千、block 8 千／2.6 千／9 百、
doll 1 萬／3 千／1.4 千、skeleton 3.2 萬／5.7 千／2.5 千。detail 0 的群眾版本都在 6 千以下。

`examples/action` 裡有骷髏兵（`bones`）和石魔像（`golem`）可以參考。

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
武器單獨看：`mooso prop '{"type":"spear"}' out.png`（見 `prop`）。
