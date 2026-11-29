# 文字 MSDF 方案

> 本文只写**文字距离场**。图标 MTSDF 已完成（`docs/todo-graphics.md`），那套管线
> 与本文的差别恰恰在「字号可变」这一条上：图标的目标尺寸是调用方给的，文字的
> 目标尺寸是排版给的，且可以是任意浮点数。
>
> 一句话结论：**做，但只做一半** —— ASCII + 标点走 MSDF，CJK 与 ≤12px 保持
> 逐字号栅格化。全量替换在 CJK 体量下不划算，小字号也没有收益。

---

## 1. 现状盘点

| 文件 | 职责 | 关键点 |
|---|---|---|
| `src/graphics/font_atlas.hpp/.cpp` | 图集 + 排版 + 顶点发射 | 503 行；`Glyph` 存 `*_ratio`（相对像素字号）；shelf packing；脏矩形 |
| `src/graphics/font_face.hpp/.cpp` | FreeType 封装 | `FT_LOAD_RENDER \| FT_LOAD_TARGET_NORMAL`（**默认开 hinting**） |
| `src/graphics/font_atlas_builder.cpp` | 启动期烘焙 | 2048²、16px、ASCII + 标点 + `COSINE_CJK_FONT` |
| `src/backend/vulkan/renderer.cpp` | 纹理上传 | `eR8G8B8A8Srgb` → **MSDF 必须换成 UNORM**（见 §4.2） |
| `src/shaders/ui.slang` | kind=0 `color * tex` | 无任何距离场逻辑 |

当前字号策略是「按整数物理像素重栅格化」：

```cpp
int FontAtlas::glyph_pixel_size(float size) const { return quantize_size(size * pixel_ratio_); }
uint64_t FontAtlas::glyph_key(char32_t cp, int px)  // key 含字号 → 每档字号一套字形
```

这套机制**在固定字号下是清晰度最优解**（FreeType 的 hinting + 整像素 advance）。
MSDF 放弃的是 hinting，换来的是「任意字号、任意缩放、无级描边」。所以它不是纯粹的提升，
是一次精度换自由度的置换。

---

## 2. 为什么文字比图标难

| 约束 | 图标（已完成） | 文字 |
|---|---|---|
| 目标尺寸来源 | 调用方给 `rect`，通常整数 | 排版给的浮点 `size`，可以是 13.7 |
| 烘焙分辨率 | 固定 cell 96px，`px_range` 是**像素** | `px_range` 必须是 **em 单位**，否则描边宽度随字号变 |
| 字形数量 | 8 个手写几何 | ASCII ~100，CJK 常用 3500+ |
| 小尺寸表现 | 16px 图标仍可读 | **12px CJK 必须 hinting**，否则笔画糊成一坨 |
| advance | 无关 | hinted 是整像素，MSDF 是精确 em → 混排会错位 |
| 生成成本 | 离线，一次性 | 运行时按需生成 CJK 单字 ≈ 10–30ms，会掉帧 |

最后一条决定了架构：**MSDF 字表必须是「预先知道字符集」的**，而现在的
`glyph_loader` 是「遇到未见过的 codepoint 就现场烘」。两者不能简单合并。

---

## 3. 三个候选方案

### A. 全量 MSDF（ASCII + CJK 全烘焙）

- 3500 常用字 @ em 48px、cell 64（含 padding/range）→ 3500 × 64² ≈ **14.3M px**
  → 一张 4096² 装不下（16.7M px，去掉 padding 后刚好临界，还要留描边余量）
- 存 RGBA8 = **67MB 显存**，加载 = 解析 4096² PNG（~200ms）
- 12px CJK 无 hinting，糊
- ❌ 否决

### B. 混合：MSDF 管矢量，位图管小字/缺字（推荐）

- MSDF 表里的字形：任意字号、任意缩放、可描边
- 位图路径（现有机制）保留：≤ 阈值字号、MSDF 表里没有的 codepoint、CJK
- 两条路径共用**同一张纹理**、同一个 `FontAtlas`、同一个 kind=0/3 分派
- ✅ 采纳

### C. 只做「大字号 MSDF」（>32px 才用）

- 收益面比 B 小（大字号本来位图就够清晰，只是内存大）
- 但确实是 CJK 最痛的点：96px 中文标题现在要单独栅格化一份 96px 图集
- 作为 B 的一个特例，不需要单独方案

---

## 4. 详细设计（方案 B）

### 4.1 顶点与 shader：**零新增 kind**

关键洞察：`kind=3` 的 fragment 已经就是「MSDF 图集采样 + 可选描边」，
而文字的 quad 结构与图标**完全同构**（一个矩形 + uv + px_range + outline）。
所以文字 MSDF 直接复用 `VertexKind::Atlas = 3`：

```cpp
// FontAtlas::append_glyph 内，msdf 字形分支
batch.add_vertex({x0, y0}, color, {u0, v0}, {/*half 不用*/},
                 {px_range_px, outline_px}, static_cast<uint32_t>(VertexKind::Atlas));
```

`px_range_px = 2 * range_em * size`（每字形按目标字号算）。注意符号：
msdfgen 用 `A = 0.5 + d/(2*range)`（d 正 = 内部），图标用 `A = 0.5 + d_px/px_range`。
所以文字侧要取反：

```hlsl
// ui.slang，fragKind==3 的填充路径
float sd = msdf_median(tex.rgb);                    // 0.5 = 边界
float w  = 0.5 * max(fwidth(sd), 1e-5);             // ← 比图标窄一半
float coverage = 1.0 - smoothstep(0.5 - w, 0.5 + w, sd);
```

**唯一要改 shader 的地方**：图标现在用 `w = max(fwidth(sd), 1e-5)`（过渡区 = 2 像素，
偏软，图标够用）；文字要锐，需要 `0.5 *`。用一个顶点位区分，或者干脆把网格也改成 0.5
（图标实测 1~3px 过渡，改后 1~1.5px，看起来更利，但会动快照基线 → 放到 P0 单独一档验证）。

### 4.2 纹理格式必须改成 UNORM

`renderer.cpp:426` 现在是 `eR8G8B8A8Srgb`。距离是**数据**不是颜色，sRGB 解码会把
`median(RGB)` 的线性距离映射歪掉（与图标图集当时的坑同一个）。

顺带这里有个**现存的语义瑕疵**值得一并修：

```hlsl
if (vertIn.fragKind == 0u) return vertIn.fragColor * texture.Sample(uv);
```

位图字形的 `rgb = a = coverage`（`add_glyph` 里三通道都写 alpha），
而 sRGB 纹理会把 `tex.rgb` 做 sRGB→线性解码，`tex.a` 不解码。
于是 `fragColor.rgb * linear(coverage)` 让边缘偏暗一点（预乘管线的正确做法是
只用 `tex.a` 当覆盖率）。改成 UNORM 后 rgb 不再被解码，这条自动消掉。

> ⚠️ 改 UNORM 会让位图文字的边缘亮一档 → `test_ui_style_snapshot` /
> `test_ui_render_snapshot` 基线要重录（重录流程见 §9）。

### 4.3 数据格式

沿用图标图集那套（PNG + 极简 JSON），字段按 em 单位：

```json
{
  "em_size": 48.0,
  "range_em": 0.0833,
  "atlas": { "width": 1024, "height": 1024 },
  "metrics": { "ascent": 0.928, "descent": -0.244, "line_height": 1.172 },
  "glyphs": [
    { "cp": 65, "u0": 0.0098, "v0": 0.0098, "u1": 0.0684, "v1": 0.0879,
      "advance": 0.674, "w": 0.643, "h": 0.562, "bx": 0.020, "by": 0.728,
      "plane": 0 }
  ]
}
```

- `range_em = 4 / em_size`（4 像素 @ 烘焙分辨率，够 2px 描边 + 抗锯齿）
- `w/h/bx/by` 是**em 比例**，与 `FontAtlas::Glyph` 的 `width_ratio` 等字段一一对应
  → 运行时不需要新结构，`Glyph` 直接填
- 需要多平面（emoji/CJK 超大表）时 `plane` 作为图集槽索引；P0 恒为 0

### 4.4 `FontAtlas` 扩展

```cpp
struct Glyph {
    // ... 现有字段
    bool msdf = false;          // 新增：决定顶点 kind
    float range_em = 0.0f;      // 新增：只有 msdf 字形有效
};

// 新增：直接喂烘焙好的 MSDF 位图（RGBA，rgb = 三通道距离，a = 真 SDF）
bool add_msdf_glyph(char32_t codepoint, const unsigned char* rgba,
                    int width, int height, int pitch,
                    float advance_ratio, float bearing_x_ratio, float bearing_y_ratio,
                    float range_em, float em_size);

bool load_msdf_atlas(const std::string& png, const std::string& json, std::string* error = nullptr);
```

`add_glyph`（位图）保持不变，`msdf` 默认 false。两种字形在同一张纹理里 shelf packing，
互不干扰 —— 因为 `Glyph` 上的标记决定顶点 kind，不决定纹理区域。

`glyph()` 的 fallback 链要补一条：MSDF 模式下若目标字号 < `kMsdfMinPx`（建议 13），
优先找**位图**字形；找不到再退回 MSDF（放大/缩小都还能看）。

### 4.5 字号与度量

MSDF 字形的 `advance_ratio` 来自**未 hinting** 的轮廓，是精确 em 值。
位图字形的 `advance_ratio` 来自 hinted `slot->advance.x / 64 / px`，整像素。

同一行里混两种字形会出现 ≤0.5px 的累积漂移。取舍：

- **推荐**：同一 `size` 下若该字号走 MSDF 路径，则该行所有字形都用 MSDF 版的 advance
  （用 `FT_LOAD_NO_HINTING` 单独取一次 advance 缓存住）。缺字回退键仍接受漂移。
- 不做 kerning（本来就没有），不做 ligature，与现状一致。

`measure()` / `measure_wrapped()` 的入参不变，内部 `glyph_pixel_size(size)` 在 MSDF
模式下返回 0（表示「与字号无关」），`glyph()` 用 0 查表 → 命中 MSDF 表。
这样排版代码**一行都不用改**。

### 4.6 生成管线

两条路，按 codepoint 归属分工：

| 路径 | 内容 | 时机 | 依赖 |
|---|---|---|---|
| 离线烘焙 | ASCII + 常用标点（~110 字形） | 开发期，产物入库 | `tools/msdf_font_gen`（FreeType + msdfgen） |
| 运行时按需 | CJK（仅当 ≥ `kMsdfMinPx`） | 首次遇到时 | 直接链 `msdfgen` core（~1MB 代码） |

离线工具骨架（与 `tools/mtsdf_gen` 同构，复用其 PNG 写出与 JSON 写出）：

```cpp
// tools/msdf_font_gen/main.cpp
FT_Face face = ...;                                  // 与运行时同一份字体
FT_Set_Char_Size(face, 0, em_size * 64, 72, 72);     // 注意：不设 DPI 会影响 range
for (char32_t cp : codepoints) {
    FT_Load_Char(face, cp, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
    msdfgen::Shape shape;
    msdfgen::loadGlyph(shape, face, cp);             // msdfgen-ext 或手写 FT_Outline → Shape
    shape.normalize();                               // 关键：确保 -1..1 归一化与图标一致
    msdfgen::EdgeColoringSimple coloring(shape, 3.0);
    generateMtsdf(bitmap, shape, ...);               // range = range_em * 2（shape 空间）
    // 打包 + 写 PNG/JSON
}
```

**`msdfgen-ext` 需要 FreeType（已有）和 tinyxml2（SVG 才需要）**。
若不想拉 `msdfgen-ext`，可以手写 `FT_Outline → msdfgen::Shape` 的转换（约 120 行，
处理 conic→quadratic，TrueType 全是二次贝塞尔，不难）。

### 4.7 小字号回退阈值

| 字号 | 路径 | 理由 |
|---|---|---|
| ≤ 12px | 位图（hinting） | MSDF 单像素过渡区 ≈ 整个笔画宽度 |
| 13–31px | MSDF（ASCII）/ 位图（CJK） | ASCII 笔画细但结构简单 |
| ≥ 32px | MSDF（两者都走） | 大字号是 MSDF 收益最大区间（省图集、可描边） |

阈值做成可配置（`FontAtlas::set_msdf_min_px`），默认 13，便于 A/B 对比。

---

## 5. 预算

| 项 | 现在（位图） | MSDF 后 |
|---|---|---|
| 纹理内存 | 2048² RGBA8 = **16.8MB**（ASCII 16px） | 1024² RGBA8 = **4.2MB**（ASCII 48em）+ 位图部分 |
| 启动耗时 | 烘焙 ~110 字形 @16px ≈ 30ms | + MSDF 生成 ~110 字形 @48em ≈ 150–250ms（可磁盘缓存） |
| 每帧 | 字形 1 quad / 2 tri | **不变**（MSDF 也是 1 quad） |
| 顶点上传 | 52B/顶点 | **不变**（复用 kind=3 的 extra） |
| 96px CJK 标题 | 需单独 96px 字形，~4KB/字 | 复用 48em 那一份，**0 额外** |

MSDF 对 ASCII 是净赚（更少内存、任意字号）；对 CJK 是「大字号省图集，小字号仍要位图」。
这就是为什么方案 A（全量）不划算：CJK 的收益区间只有大字号，而大字号在 UI 里占比小。

---

## 6. 分阶段任务

### P0 · 地基（不动排版，可独立验证）

1. `renderer.cpp:426` / `:511`：字体纹理 `eR8G8B8A8Srgb` → `eR8G8B8A8Unorm`；
   重录两个快照基线。
2. `FontAtlas::Glyph` 加 `msdf` / `range_em`；`add_msdf_glyph`；`append_glyph` 按标记分派 kind。
3. `tools/msdf_font_gen`：ASCII + 标点 → `assets/msdf/ui_text.{png,json}`。
4. `load_msdf_atlas` + `Renderer` 启动时加载（找不到就跳过，纯位图回退）。
5. shader：`w = 0.5 * fwidth` 只对文字生效（用 `extra.y < 0` 当「文字」标记，或新增
   一个 kind=4 更干净 —— **P0 阶段实测后再决定**）。

**判据**：`COSINE_TEXT_MSDF=1` 打开后，16px 与 48px 的同一句话肉眼一致；
`test_text.cpp` 全绿；关掉开关行为与现在**逐像素相同**。

### P1 · 描边与发光

- `FontAtlas::append_text(..., TextStyle{outline_px, outline_color})`（或 `Label` 上加）
- 复用 kind=3 的 `extra.y` 路径，符号按 §4.1 处理
- `ui_demo` 加「文字描边」分区：1/2/3px、双色、16/32/64px
- **判据**：2px 描边在 16px / 64px 下宽度一致（像素量，不是比例）

### P2 · 小字号与 CJK 策略

- `set_msdf_min_px` + `glyph()` 回退链
- 运行时 CJK MSDF（可选，走 `msdfgen` core）：只在「大字号 + 缺字形」时生成，
  生成结果落磁盘缓存（`build/cache/msdf/<hash>/<cp>.bin`）
- **判据**：12px 中文与现在**完全一致**；96px 中文不再占图集

### P3 · 清理

- 如果 P1/P2 都稳，评估删掉 `quantize_size` 的多档共存路径
  （只留「MSDF 表 + 一个位图回退档」）—— 这是真正省内存的一步
- 同步 `.design/SPEC.md` 的字体小节

---

## 7. 测试计划

| 用例 | 断言 |
|---|---|
| `test_font_msdf` | JSON 解析、em 比例换算、`px_range_px` 随字号线性 |
| `test_font_msdf_render` | 同一字形 16/32/64px 的边缘过渡 **1~1.5 物理像素**（对比位图的 1px） |
| `test_font_msdf_mixed` | 一行里 MSDF（ASCII）+ 位图（CJK）混排，基线不漂 > 1px |
| `test_font_msdf_fallback` | 关掉 MSDF 资源 → 纯位图路径，输出与 P0 前**逐像素相同** |
| 快照 | `test_ui_style_snapshot` / `test_ui_render_snapshot` 重录一次（UNORM 改动） |

跨 DPI：`COSINE_UI_SCALE=1/1.5/2` 下同一段文字的**布局结构必须一致**（这是 MSDF
相对逐字号栅格化最大的结构优势：字形不再随 `pixel_ratio` 重新烘焙）。

---

## 8. 风险与回退

| 风险 | 触发条件 | 回退 |
|---|---|---|
| 小字号发糊 | MSDF 阈值设错 | `set_msdf_min_px(999)` → 全位图 |
| 单字生成卡帧 | 运行时 CJK MSDF | 关掉 `COSINE_TEXT_MSDF_RUNTIME` |
| 图集缺字 | 字表没覆盖 | `glyph_loader` 走位图路径（现有机制，天然兜底） |
| 快照全变 | UNORM 改动 | 独立 commit，基线单独重录可回退 |
| 依赖膨胀 | 链 `msdfgen` core 进产品 | 只保留离线工具，运行时纯读图集 |

**关键**：MSDF 是**附加路径**，不是替换。任何阶段出问题都能用环境变量退回位图，
这也是选方案 B 而不是 A 的核心理由。

---

## 9. 快照重录流程（UNORM 改动会用）

```bash
# test_ui_style_snapshot / test_ui_render_snapshot 的基线在源码里
# 1) 把 kBaselineHash 置 0
# 2) 跑一次，程序会打印 record baseline: set kBaselineHash = 0x........
# 3) 填回去，ctest 复跑
./build/test/test_ui_render_snapshot.exe
```

---

## 10. 已决策

- **不做全量 CJK MSDF**：3500 字 @64px cell ≈ 67MB + 4096² 纹理，且 12px 无 hinting 会糊。
- **复用 `kind=3`**，不新增 `VertexKind`：文字的 quad 结构与图标同构，`extra` 的语义
  （`px_range`, `outline_px`）恰好都能对上。
- **`px_range` 用 em 单位**：字号可变时只有 em 是稳定量；运行时按 `2*range_em*size`
  换算成像素传给 shader。
- **纹理改 UNORM**：距离是数据；顺带修掉位图字形 `rgb` 被 sRGB 解码导致的边缘偏暗。
- **不链 `msdfgen` 进产品**（P0/P1）：先走离线工具 + 纯读图集；运行时生成留到 P2 且默认关。

## 11. 待决问题

1. **shader 里怎么区分「图标」和「文字」**：现在 `kind=3` 共用。选项是 (a) 用 `extra.y < 0`
   当标记（省一个 kind，但语义脏）；(b) 新增 `kind=4`（干净，但多一个分支）。
   → P0 实测过渡宽度后再定，倾向 (b)。
2. **`msdfgen-ext` 是否引入**：只为了 `FT_Outline → Shape` 的转换。手写约 120 行能省掉
   一个 FetchContent（`msdfgen-ext` 会拉 tinyxml2）。
3. **CJK 是否值得做 MSDF**：如果产品里中文最大字号 ≤ 32px，CJK 侧收益接近零，
   P2 可以整体砍掉，只保留 ASCII 路径（那 MSDF 就退化成「拉丁文字专用」）。

---

参考：
- `docs/font_atlas.md` §7/§8/§9（现状、DPI、已知限制）
- `docs/todo-graphics.md` G2（字体 MSDF 的原始评估，本文取代其结论）
- `.design/SPEC.md` 抗锯齿小节（kind 语义与 SDF 契约）
