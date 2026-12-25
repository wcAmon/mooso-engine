# 世界（world）

世界是一份「配方」：地形、分區、建築、擺設都是從配方算出來的，可以大到幾十公里。
引擎把世界切成一塊一塊（預設 64 m），玩家走到哪裡才算到哪裡，遠處用比較粗的版本。

    "world": {
      "seed": 7, "extent": 4096, "chunk": 64, "levels": 6,
      "terrain": {"amplitude": 34, "scale": 420, "ridged": 0.35, "octaves": 5},
      "zones": [ … ], "regions": [ … ], "flatten": [ … ], "structures": [ … ],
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
`amplitude`／`roughness` 這一區地形起伏與粗糙的倍率。

`env`（光與天氣，走進這一區時會慢慢變過去）：

| 欄位 | 意思 |
|---|---|
| `sunAngle` | `[方位, 仰角]`（度）。仰角低＝清晨或黃昏，影子長 |
| `sun` `sunColor` | 太陽的亮度（白天約 6，夜晚 0.2，室內 0）、顏色 |
| `zenith` `horizon` `sky` | 天頂、地平線的顏色，天空的亮度 |
| `ambient` `gi` | 環境光、反射光的強度 |
| `fog` `fogColor` `fogFalloff` `fogBase` `fogMax` | 霧（0.002 清爽、0.01 很濃） |
| `cloud` | 雲量 0–1 |
| `exposure` `autoExposure` `bloom` `shafts` `saturation` `contrast` `vignette` | 曝光與後製 |
| `wind` | 風（樹和草擺動） |

`scatter`（自動撒在地上的東西）：`prop`（見下面「擺設」）、`density`（每平方公尺幾個）、
`clump`（成群的大小，公尺；0＝平均）、`scale` `[最小, 最大]`、`slopeMax`（太陡不長）、`above`／`below`（高度範圍）。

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
`wallKind`／`floorKind`（concrete tile wood stone …）、`ceiling`、`lampRange`、`blend`、`floorY`。
室內要暗，就給它一個 `sun: 0`、`sky` 很低的分區。

### camp：營地

    {"type": "camp", "at": [0, -110], "radius": 24, "tents": 5, "tentColor": "#c9b891", "bannerColor": "#a3261d"}

一圈木牆（門朝南）、帳篷、旗子、火把（會發光）、瞭望塔、箱子。底下的地會自動整平。

### prop：單一個擺設

    {"type": "prop", "prop": {"type": "tower", "height": 9}, "at": [40, -12], "yaw": 30, "scale": 1.2,
     "light": "#ffb060", "lightPower": 8, "lightRange": 12, "lightY": 3}

## 擺設的種類（prop 的 type）

rock tree pine bush grass crate barrel tent banner torch fence wall pillar lamp machine pipe door tower，
以及所有武器（見 character）。常用的參數：

| type | 欄位（預設） |
|---|---|
| `rock` `bush` | `size`、`seed`、`color`／`leaf` |
| `tree` `pine` | `height`（5.5／7）、`seed`、`leaf`、`bark` |
| `crate` `barrel` | `size`／`radius` `height`、`material`: wood／metal、`color`、`trim` |
| `wall` | `length` 4、`height` 3、`thick` 0.6、`material`、`crenel`（城垛） |
| `pillar` | `radius`、`height`、`sides` |
| `lamp` | `style`: post／ceiling、`height`、`light`、`power` |
| `tower` `tent` `banner` `torch` `fence` `machine` `pipe` `door` | `height`／`width`／`length`／`radius`、`color` |

`seed` 不同，長出來的石頭和樹就不同。

## markers

室內地圖以外也可以自己放標記：`"markers": [{"name": "1", "at": [30, -40]}]`。
