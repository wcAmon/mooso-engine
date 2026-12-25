# 道具與場景物件（prop）

武器、石頭、樹、箱子、牆、攤位、水井…都是從一份 JSON 規格算出來的網格，沒有模型檔。有兩層：

- **內建種類**：`{"type": "rock", "size": 1.5}`。常用的東西已經做好，給幾個參數就有。
- **物件配方**：`{"type": "model", "parts": [...]}`。用基本形狀加修改器把任何東西組出來
  （做法和 Blender 的修改器堆疊相同，只是全部在引擎裡算，不需要 Blender）。

道具用在三個地方：人物的 `weapons`、世界的 `scatter`／`structures`／`models`（見 `world`）、物件配方裡的零件。

## 單獨看一個道具：mooso prop

    mooso prop '{"type":"tree","style":"sakura","height":6}' out.png     # 規格直接寫在命令列
    mooso prop models/gate.json out.png                                  # 一份規格檔
    mooso prop game.json out.png --index 3                               # 遊戲包的世界裡第 3 種道具（不給 --index 就列出全部）
    mooso prop models/gate.json out.png --obj gate.obj --lod mid         # 匯出網格（mid／far＝中、遠距離的版本）

圖上由左到右是三個角度、中距離版本、遠距離版本。指令會印出：

    道具「model」：1344 個三角形（中距離 402、遠距離 110），980 個頂點，大小 11.70 × 6.49 × 2.90 m，生成 23 ms
    碰撞外框：(-4.60, 0.00, -0.35)～(-3.90, 5.60, 0.35)

寫了卻沒被用到的欄位會提醒（`注意：sizee：這個欄位沒有被用到`）；不認得的形狀、修改器、種類會直接報錯並列出可用的。

座標：道具的原點在**底部中心**，Y 朝上，正面朝 -Z。武器的原點是握點，刃朝 +Y。

## 每個道具都會自動做的事

- **烘遮蔽**：零件之間的縫、貼地的地方會暗下去（每個頂點打幾十條射線）。`"ao": false` 關掉，
  或 `"ao": {"rays": 64, "dist": 0.8, "strength": 0.85}` 自己調。
- **三級遠近版本**：近的用完整的，中、遠距離的由減面產生（二次誤差法），世界會照距離自動換。
- **碰撞外框**：預設是整個網格的外框；物件配方可以用 `"box": [[x0,y0,z0],[x1,y1,z1]]` 自己指定
  （例如只有柱子擋路）。任何道具都可以寫 `"solid": false`：不擋路、不擋子彈，純裝飾（碎石、落葉堆、矮草叢）。
- `"scale"`：整個放大縮小。`"seed"`：同一種東西換一個長相。

面數預算：同一個畫面上會出現很多個的（石頭、草、木箱）幾百到一兩千；一個場景只有幾個的地標可以到一兩萬。
`mooso check` 會列出道具總面數，單一種超過 6 萬會提醒。

## 內建種類

| type | 欄位（預設） |
|---|---|
| `rock` | `size` 1、`shape`: boulder／slab（石板）／spire（石柱）、`color`、`moss`（苔的顏色）、`roughness`、`strata`（層理） |
| `tree` | `style`: oak／birch／maple／sakura／willow／dead、`height`、`leaf` `leaf2` `bark`（顏色）、下面的進階欄位 |
| `pine` `bush` | 松樹、灌木（`size` 0.8）；欄位同 tree |
| `grass` | `size` 0.45、`blades` 9、`color`、`tip` |
| `crate` `barrel` | `size` 1／`radius` 0.32 `height` 0.9、`material`: wood／metal、`brace`、`trim` |
| `wall` | `length` 4、`height` 3、`thick` 0.6、`material`: stone／wood／concrete…、`crenel`（城垛）、`style`: `palisade`（削尖的原木柵，`log` 原木半徑） |
| `fence` | `length` 3、`height` 1.1、`color` |
| `pillar` | `radius` 0.35、`height` 4、`sides` 12、`flutes`（凹槽數） |
| `tent` | `radius` 2.2、`height` 2.8、`color`、`trim` |
| `banner` | `height` 4.2、`color`（旗面會飄） |
| `torch` | `height` 1.6、`light`（火的顏色）、`power` |
| `lamp` | `style`: post／ceiling、`height` 3.2、`light`、`power` |
| `tower` | 瞭望塔：`height` 7、`width` 2.6、`color`、`roof` |
| `machine` `pipe` `door` | 室內用：`width` `height` `depth`／`length` `radius`、`color`、machine 的 `light` |
| 武器 | spear sword greatsword katana dagger bow shield axe staff rifle pistol smg shotgun arrow（欄位見 `character`） |

樹的進階欄位：`density`（葉子的密度倍率）、`leafSize`、`spread`（樹冠寬度倍率）、`branches`（主枝數）、
`levels`（分枝層數 1–3）、`leaves`（葉片數）、`angle`（主枝張開的角度）、`droop`（下垂）、`wiggle`（枝條的彎曲）。
樹是先長骨架（樹幹 → 主枝 → 細枝）再包成管子、最後撒葉片；分枝規則參考 Weber–Penn 的參數化樹。

## 物件配方：`"type": "model"`

    {
      "type": "model",
      "color": "#5e4532", "material": "wood", "rough": 0.85,          ← 整個物件的預設材質
      "box": [[-4.6, 0, -0.35], [-3.9, 5.6, 0.35]],                   ← 碰撞外框（可不寫）
      "parts": [
        {"shape": "cylinder", "radius": 0.3, "radius2": 0.25, "height": 5.7, "sides": 10, "segments": 6, "at": [4.2, 0, 0],
         "mods": [{"noise": 0.012, "scale": 3}, {"mirror": "x"}, {"weather": 0.7, "scale": 4}]},
        {"shape": "box", "size": [9.7, 0.34, 0.36], "at": [0, 4.45, 0], "mods": [{"bevel": 0.03}]},
        {"shape": "box", "size": [0.3, 0.26, 0.3], "at": [0, 1.4, 0], "color": "#ffb45a", "glow": 6}
      ]
    }

一個物件是好幾個零件；每個零件先選一個形狀，再**照順序**套修改器。完整的例子在 `examples/musou/models/`
（寨門、水井、攤位、石燈籠、營火、推車、陶罐、路標）。

### 零件共用的欄位

`at` `[x, y, z]`、`rot` `[x, y, z]`（度）、`scale`（數字或 `[x, y, z]`）、
`color`、`material`（plain wood stone steel gold rust cloth leather glass concrete tile grass leaf …）、
`rough`（0 亮–1 霧）、`metal`（0–1）、`glow`（發光的亮度，約 2–8）、`wind`（0–1，會被風吹動）、
`hard`（幾度以上的折角算硬邊；預設 40）、`twoSided`。沒寫的沿用整個物件的。

### 形狀（shape）

| shape | 欄位 | 原點 |
|---|---|---|
| `box` | `size` `[寬, 高, 深]`、`segments` `[x, y, z]`（要彎、要加噪聲時切細一點） | 底部中心 |
| `sphere` | `radius`（數字或 `[x, y, z]`）、`segments` | 底部 |
| `cylinder` `cone` | `radius`、`radius2`（頂端的半徑）、`height`、`sides`、`segments` | 底部中心 |
| `lathe` | `profile` `[[半徑, 高], …]` 繞 Y 轉一圈、`sides` | 軸在原點 |
| `extrude` | `outline` `[[x, y], …]`（XY 平面上的輪廓）、`depth`（沿 Z 的厚度，前後各一半） | 輪廓的原點 |
| `tube` | `path` `[[x,y,z], …]`、`radius`（數字，或沿路變化的陣列）、`sides`、`smooth`（把折線修圓）、`squash`、`caps` | 路徑的座標 |
| `plane` | `size` `[寬, 深]`、`segments`、`twoSided` | 中心 |
| `blob` | 距離場：好幾個球、膠囊、方塊融合成有機的形狀（見下面） | |
| `prop` | `"prop": "crate"` 或 `{"type": "crate", "size": 0.6}`：把另一個道具（含世界裡具名的物件）當零件 | |
| `group` | `"parts": [...]`：一組零件共用位置、旋轉、顏色（寫了 `parts` 就是 group） | |

### 修改器（mods）

| 修改器 | 意思 |
|---|---|
| `{"bevel": 0.02}` | 倒角：邊磨圓一點，光才會勾出邊線（`angle`：幾度以上的邊才倒，預設 30）。同時啟用加權法線，平面不會跟著變圓 |
| `{"subdivide": 1}` | Catmull-Clark 細分 0–4 次。要保留的硬邊先用 `{"crease": 30}`（`sharp` 0–10） |
| `{"smooth": 3}` | 把頂點磨平幾次（`amount` 0–1） |
| `{"solidify": 0.02}` | 把一片面長出厚度 |
| `{"noise": 0.05, "scale": 2}` | 表面起伏。`kind`: fbm／ridged（稜線、裂紋）／cells（塊狀）、`octaves`、`along` `[x,y,z]`（只往一個方向推）、`seed` |
| `{"taper": 0.6}` | 沿軸收窄到 0.6 倍；`{"twist": 45}` 扭轉；`{"bend": 30, "toward": "x"}` 彎曲。`axis`: x／y／z（預設 y） |
| `{"weather": 0.6, "scale": 5}` | 風化：邊角磨亮（`wear`）、凹處與底部變髒（`dirt`），兩個可以分開給 |
| `{"tint": 0.2, "scale": 3}` | 顏色的深淺變化；`bottom`／`top`：由下到上的明暗 |
| `{"array": 8, "offset": [0.3, 0, 0]}` | 複製成一排；`{"array": 12, "around": "y"}` 繞一圈（`angle`、`start`、`center`）。`jitter` `turn` `vary`：每一份的位置、角度、深淺稍微不同 |
| `{"mirror": "x"}` | 對著整個物件的原點鏡射一份（`center` 可以改） |
| `{"scatter": {零件}, "spacing": 0.2}` | 在這個零件的表面上撒東西（鉚釘、苔、蘋果…）：`spacing` 最小間距、`max`、`up`（只撒朝上的面，0–1）、`align`: normal／up、`scale` `[小, 大]`、`sink`、`vary`、`seed` |

`array` 與 `mirror` 是在**整個物件的座標**裡複製：零件先照 `at`／`rot` 擺好再複製，
所以 `{"at": [1.2, 0, 0.7], "mods": [{"mirror": "x"}, {"mirror": "z"}]}` 就是四個角各一根柱子。
`prop` 與 `group` 零件只能用這兩個修改器。

順序有差：先 `noise` 再 `bevel` 會把起伏的邊也倒掉；先 `bevel` 再 `subdivide` 會把倒角磨圓；`weather` 通常放最後。

### blob：有機的形狀

    {"shape": "blob", "blend": 0.08, "floor": true, "color": "#56603a", "top": "#6f7f45",
     "items": [{"ball": [0, 0.05, 0, 0.22, 0.09, 0.22]},
               {"capsule": [0, 0, 0,  0.3, 0.2, 0,  0.05, 0.03]},
               {"cut": {"box": [0.1, 0.1, 0, 0.05, 0.05, 0.05, 0.01]}}],
     "noise": {"amount": 0.03, "scale": 8}}

`ball` `[x, y, z, r]` 或 `[x, y, z, rx, ry, rz]`；`capsule` `[x0,y0,z0, x1,y1,z1, r0, r1]`；
`box` `[cx,cy,cz, 半寬,半高,半深, 圓角]`；外面包一層 `{"cut": …}` 表示挖掉。
`blend`：融合處的圓滑程度；`floor`：把地面以下切掉；`top`：朝上的面用另一個顏色（苔、雪、草皮）；
`step`：取樣的格子大小（越小越細、越慢）。適合石堆、土丘、麵團、肉塊、骨頭這類沒有稜角的東西。

## 在世界裡使用

    "world": {
      "models": {"gate": "models/gate.json", "hut": {"parts": [...]}},        ← 具名的物件：值是檔名或規格
      "structures": [{"prop": "gate", "at": [0, -38], "yaw": 180}],           ← 用名字擺
      "zones": [{"scatter": [{"prop": "hut", "density": 0.0005}]}]
    }

具名的物件可以當成種類名字用在任何放道具的地方（包括另一個物件配方的 `prop` 零件）。
檔名相對於 `game.json` 的資料夾；匯出時會自動併進遊戲包。

## 做法的出處

倒角與加權法線、Catmull-Clark 細分與摺邊、外殼、位移、簡單變形、陣列與鏡射、表面散佈（Poisson-disk）、
減面（Garland–Heckbert 二次誤差）、頂點遮蔽烘焙，對應 Blender 的 Bevel／Weighted Normal／Subdivision Surface／
Solidify／Displace／Simple Deform／Array／Mirror／Distribute Points on Faces／Decimate (Collapse)／烘焙 AO。
這些是照 Blender 4.5 LTS 與 5.0–5.3 的手冊與 release notes 整理後，在引擎裡用 C++ 重新實作的
（`engine/gen/poly.cpp`、`lod.cpp`、`model.cpp`、`flora.cpp`、`engine/core/noise.h`）；引擎不讀 .blend，也不需要安裝 Blender。
