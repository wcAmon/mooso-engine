# 世界（world）

世界是一份「配方」：地形、分區、建築、擺設都是從配方算出來的，可以大到幾十公里。
引擎把世界切成一塊一塊（預設 64 m），玩家走到哪裡才算到哪裡，遠處用比較粗的版本。

    "world": {
      "seed": 7, "extent": 4096, "chunk": 64, "levels": 6,
      "terrain": {"amplitude": 34, "scale": 420, "ridged": 0.35, "octaves": 5},
      "zones": [ … ], "regions": [ … ], "flatten": [ … ], "structures": [ … ],
      "models": { … },
      "spawn": [0, 0]
    }

看結果：`mooso shot game.json out.png --top 80`（俯視）、`--at x,z --yaw 90`（站在那裡平視）、
`mooso fly game.json`（高速飛過去，確認沒有破洞）。

| 欄位 | 意思 | 預設 |
|---|---|---|
| `seed` | 換一個數字就是另一個世界 | 1 |
| `extent` | 世界的半徑（公尺）：範圍是 ±extent | 2048 |
| `chunk` | 最細的一塊多大 | 64 |
| `levels` | 遠近分幾層（每一層大一倍）；世界越大要越多層 | 5 |
| `spawn` | 玩家預設的出生點 `[x, z]` | `[0, 0]` |

## terrain：地形

`amplitude` 高低差（公尺）、`scale` 一座山大概多寬、`ridged`（0–1）稜線的尖銳程度、`octaves` 細節層數、
`warp` 扭曲、`base` 基準高度、`edgeFall` 世界邊緣往下沉多少。室內關卡用小的 amplitude（3–8）。

## zones：分區（地貌＋天氣）

    {"name": "dunes", "ground": "#c9a868", "ground2": "#b48e55", "rock": "#9a7f5f", "groundKind": "sand",
     "amplitude": 0.55, "roughness": 0.6,
     "env": {"sunAngle": [150, 58], "sun": 7.5, "fog": 0.0034, "fogColor": "#d9c7a3", "cloud": 0.12},
     "scatter": [{"prop": {"type": "rock"}, "density": 0.0012, "scale": [0.6, 2.4]}]}

第一個分區是預設的（整個世界）。其他分區要靠 `regions` 或建築的 `zone` 放到地圖上。
`ground`／`ground2` 地面的兩種顏色、`rock` 陡坡的顏色、`groundKind`：grass sand snow stone ground concrete tile、
`amplitude`／`roughness` 這一區地形起伏與粗糙的倍率、
`wet`（0–1）地面濕的程度：越濕越亮、顏色越深，倒影越清楚（雨後的石板路）。

`env`（光與天氣，走進這一區時會慢慢變過去）：

| 欄位 | 意思 |
|---|---|
| `sunAngle` | `[方位, 仰角]`（度）。仰角低＝清晨或黃昏，影子長 |
| `sun` `sunColor` | 太陽的亮度（白天約 6，夜晚 0.2，室內 0）、顏色 |
| `zenith` `horizon` `sky` | 天頂、地平線的顏色，天空的亮度 |
| `ambient` `gi` | 環境光、反射光的強度 |
| `fog` `fogColor` `fogFalloff` `fogBase` `fogMax` | 霧（0.002 清爽、0.01 很濃） |
| `cloud` | 雲量 0–1 |
| `mountains` `mountainColor` | 遠山：畫在天空上的三層稜線（越遠越高、越淡）。`mountains` 是高度，0＝沒有，1＝最高的稜線約在地平線上 15 度；`mountainColor` 是山的顏色。山永遠在最遠處，走不到 |
| `exposure` `autoExposure` `bloom` `shafts` `saturation` `contrast` `vignette` | 曝光與後製 |
| `wind` | 風（樹和草擺動） |

`scatter`（自動撒在地上的東西）：`prop`（道具的規格，或 `models` 裡的名字）、`density`（每平方公尺幾個）、
`clump`（成群的大小，公尺；0＝平均）、`scale` `[最小, 最大]`、`slopeMax`（太陡不長）、`above`／`below`（高度範圍）、
`variants`（同一條規則換幾種長相：樹、松樹、石頭預設 3 種，其他 1 種）、
`spacing`（0–0.6，兩個之間至少隔多遠，以平均間距為單位；預設 0.57，不會兩棵樹長在一起；0＝完全隨機）、
`class`（畫到多遠：0＝110 公尺、1＝300、2＝800；不寫就照道具的種類決定）。

整平的地方（`flatten`、營地、戰場）預設**不撒東西**，因為那裡通常是要走、要打的。
草、碎石這種不擋路的地面植被加 `"onFlat": true` 就會連整平的地方一起長（室內照樣不長）：

    {"prop": {"type": "grass", "size": 0.34}, "density": 0.45, "clump": 11, "onFlat": true},
    {"prop": {"type": "rock", "size": 0.22, "solid": false}, "density": 0.035, "scale": [0.4, 1.3], "onFlat": true, "class": 0}

`"solid": false` 讓石頭變成純裝飾（不擋路、不擋子彈），見 `prop`。密度的參考：戰場上的草 0.3–0.6，碎石 0.02–0.05；
一塊 64 公尺見方的地在 0.5 的密度下是兩千叢，同一種東西是一次畫完的，量得到的成本很小。

## regions：把分區放到地圖上

    "regions": [{"zone": "dunes", "at": [1850, 1480], "radius": 780, "blend": 420}]

`blend`：邊緣花幾公尺過渡。分區之間地形、顏色、光線都是連續變化的，不會有接縫。

## flatten：把一塊地整平

    "flatten": [{"at": [0, -20], "radius": 60, "blend": 40}]     # 加 "height": 5 可以指定高度

戰場、營地、建築底下要平。不寫 height 就用那裡原本的高度。

## structures：建築

### rooms：室內隔間（用字元畫地圖）

    {"type": "rooms", "at": [-30, -30], "zone": "ward", "cell": 3, "height": 3.2,
     "wall": "#aab3b0", "floor": "#7f8a8c", "lampColor": "#fff1d6", "lampPower": 52,
     "grid": ["#########",
              "#S..#.1.#",
              "#.L.D.L.#",
              "#########"]}

一個字元是一格（`cell` 公尺見方）。

| 字元 | 意思 |
|---|---|
| `#` | 牆 |
| `.` | 地板 |
| `D` | 門（開口） |
| `W` | 窗 |
| `L` `l` | 吸頂燈（亮／暗） |
| `C` `B` `M` `P` | 箱子、桶子、機器、柱子 |
| `S` | 玩家出生點 |
| `0`–`9` | 標記（給 `spawns` 的 `marker` 用） |
| 空白 | 室外 |

其他欄位：`center`（true＝`at` 是整棟的中心，預設）、`roof`（要不要屋頂）、`zone`（室內用哪個分區的光）、
`wallKind`／`floorKind`（concrete tile wood stone …）、`ceiling`、`lampRange`、`blend`、`floorY`、
`wet`（0–1，地板濕的程度：剛拖過的磁磚會映出燈和人，見下面「倒影」）。
室內要暗，就給它一個 `sun: 0`、`sky` 很低的分區。

### camp：營地

    {"type": "camp", "at": [0, -110], "radius": 24, "tents": 5, "tentColor": "#c9b891", "bannerColor": "#a3261d"}

一圈木牆（門朝南）、帳篷、旗子、火把（會發光）、瞭望塔、箱子。底下的地會自動整平。

### arena：戰場

    {"type": "arena", "at": [0, 0], "half": 38, "gate": 10, "gateProp": "gate", "bannerColor": "#a3261d"}

方形的一圈木牆（邊長 2×`half`），四邊中間各開一個 `gate` 公尺寬的門；門的兩側有火把（會發光），
牆邊插旗，四個角落外面各一座瞭望塔。`gateProp`：門口要放的東西（道具規格，或 `models` 裡的名字）。
其他欄位：`wallHeight`（2.6）、`wallStyle`（palisade）、`torches`／`banners`／`towers`（true／false）、`blend`、`floorY`。
適合和遊戲包的 `bounds`（角色不能離開的範圍）搭配：`half` 比 `bounds` 大幾公尺。

### prop：單一個擺設

    {"type": "prop", "prop": {"type": "tower", "height": 9}, "at": [40, -12], "yaw": 30, "scale": 1.2,
     "light": "#ffb060", "lightPower": 8, "lightRange": 12, "lightY": 3}
    {"prop": "well", "at": [0, -70]}                    ← `models` 裡具名的物件；"type": "prop" 可以省略

`lift`：離地多高。`light…`：在這個擺設上放一盞燈（營火、燈籠）。

## models：自己組的物件

    "models": {"well": "models/well.json", "gate": "models/gate.json",
               "hut": {"parts": [{"shape": "box", "size": [3, 2.4, 3]}, …]}}

名字 → 物件配方（直接寫，或寫檔名，相對於 `game.json` 的資料夾）。之後這個名字可以當成道具的種類，
用在 `structures`、`scatter`、`arena` 的 `gateProp`，以及其他物件配方的零件裡。
物件配方怎麼寫、怎麼單獨看（`mooso prop`）見 `prop`。

## 擺設的種類（prop 的 type）

rock tree pine bush grass crate barrel tent banner torch fence wall pillar lamp machine pipe door tower、
所有武器、`model`（物件配方），以及 `models` 裡的名字。每一種的參數、三級遠近版本、遮蔽烘焙、碰撞外框見 `prop`。

`seed` 不同，長出來的石頭和樹就不同（`scatter` 的 `variants` 就是自動換種子）。

## 倒影

光滑的表面（濕的地面、磁磚、金屬、上了漆的東西）會映出畫面上的東西：沿著反射方向在上一格的畫面裡找打到的地方。
不需要設定，畫質 2 以上自動開。要看得到倒影，表面要夠光滑（粗糙度 0.3 以下最清楚，0.5 以上沒有）：
磁磚本來就有一點，`wet` 給 0.3 以上很清楚；石頭、水泥、泥土要 0.7 以上；道具與服裝是 `rough` 低於 0.3。
畫面外的東西映不出來（那裡會退回天空與環境光），所以倒影是加分的細節，不要讓玩法依賴它。

## markers

室內地圖以外也可以自己放標記：`"markers": [{"name": "1", "at": [30, -40]}]`。
