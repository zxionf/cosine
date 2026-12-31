# 主题令牌对照表（UI-11 / UI-39）

> 范围：`src/ui/style/theme.hpp` 的 `Theme` 字段与其消费方。
> 规则：**每个样式令牌必须映射到 ≥1 个 `StyleRole`，或明确标注为「度量 / 策略 / 布局」。**
> 只被赋值、无人读取的令牌视为死令牌，必须在同一任务内删除。

## 1. 三层结构

| 层 | 令牌 | 消费方式 |
|---|---|---|
| **样式** | 颜色 + 圆角档位 | 经 `StyleRole` 解析（`Node::visual_style`）或直接读令牌 |
| **度量** | 尺寸 / 字号 / 间距 | 控件直接读（无角色语义） |
| **策略** | 滚动 / 焦点 / 密度 / 过渡 | 控件或系统按开关分支 |

## 2. 样式令牌 → 角色

`StyleRole` 有 12 个：`Surface` / `Control` / `Input` / `Track` / `Accent` / `Row` / `MenuItem` /
`Tooltip` / `Chrome` / `RowSelected` / `Knob` / `Thumb`，解析实现在 `src/ui/style/style.hpp` 的
`Theme::style(role, state)`。
`ControlState` 有 5 个：`Normal` / `Hovered` / `Pressed` / `Disabled` / `Checked`（UI-40 新增）。

> **同一帧不变量**：一个控件在同一帧内，一个角色只能用一个状态。
> 过渡槽按角色索引（不是按状态），同帧内对同一角色先后请求两种状态会互相覆盖，
> 两处都拿到中间色。需要两种外观时用两个角色（UI-46 的 `Track` + `Thumb` 即由此而来）。

| 令牌 | 角色 | 语义 | 备注 |
|---|---|---|---|
| `panel_bg` | `Surface` | 面板 / 卡片底（Flush docked 面） | 默认中性灰黑；Card 带 4px 圆角+细边框 |
| `panel_border` | `Surface` | 面板 / 卡片描边（`Hovered` → accent） | 表格/弹层等仍借用它作描边 |
| `border` | 全角色 | 描边宽度（度量型样式） | 1px |
| `radius*` | 全角色 | 圆角档位 | docked `radius_panel=0`；`radius=4` 控件/card；`radius_small=3` 行/菜单项；`radius_medium=6` 浮层/窗口/tooltip；`radius_pill=1000` |
| `button_bg` / `button_hover` / `button_pressed` / `button_disabled` | `Control` | 按钮类四态（`Checked` → accent） | — |
| `text_input_bg` / `text_input_border` / `text_input_border_hover` | `Input` | 表单框：三态 + `Checked`（编辑/展开中 → accent 边框） | Checkbox/Radio 框体也走它 |
| `slider_track` / `track_hover` | `Track` | 槽（滑轨 / 进度底 / 滚动条轨道）：常态 / hover（`Pressed` → accent） | **不含滚动条滑块**（UI-46 拆出 `Thumb`） |
| `thumb` / `thumb_hover` | `Thumb` | 滚动条滑块：常态 / hover（`Pressed` → accent） | 与 `Track` 槽对比度 ≥ 2.2:1（dark 4.01 / light 3.69） |
| `slider_handle` | `Knob` | 可拖动手柄（`Hovered`/`Checked` 在主题里向 accent 混） | 当前无控件使用（Slider 改成 ImGui 形态后 grab 走 `Accent`） |
| `accent` | `Accent` / `RowSelected` / `Chrome:Checked` / `Track:Pressed` | 强调色 | 仍有 18 处直读（焦点环/播放头/选框等 accent 语义本身） |
| `accent_on` | `Accent` | accent 填充上的文字色（dark 6.62:1 / light 6.26:1） | 取代原硬编码 `0x0F1419` |
| `elevated` | 窗口底 | 浮起层底色 | `Window` / `Dialog` / `Panel::Elevated` 直接读 |
| `elevated_border` / `chrome_bg` | `Chrome` | 窗口外框 / 标题栏底色 | `Window`；活跃态仅提高边框亮度，始终 1px |
| `tooltip_bg` | `Tooltip` | 浮层底 | — |
| `row_stripe` | `Row` | 斑马纹行底色 | Table / TreeView |
| `row_hover` | `Row` | 数据行 hover 底色 | Table / TreeView |
| `selection_bg` | `RowSelected` | 选中行实色 | Table / TreeView |
| `splitter` | （应用级） | 分割条本体色 | `Splitter` |

> 读表方式：优先走 `visual_style(role, state)`；只要控件已有 `BoxStyle`，文字色就用 `style.text`
> （它已包含 Disabled 切换），不要再手写 `enabled_ ? t.text : t.text_disabled`。

## 3. 文字令牌

| 令牌 | 用途 |
|---|---|
| `text` | 正文色；`style()` 里按 `ControlState::Disabled` 自动切换成 `text_disabled` |
| `text_disabled` | 禁用态文字（也被 `Accent` 的禁用填充复用） |
| `text_muted` | 次要文字（`Image` 占位、`TreeView`/`MenuBar` 箭头、`Window` 图标） |
| `accent_text` | 「底色上的蓝字」：`DragFloat`、`TimelineView`、`Accent` 的边框 |

## 4. 度量令牌

### 字号档位（UI-41）

`BoxStyle` 除了 `text_size`（像素值）还带 `text_size_role`（`TextSize::{Body, Small, Heading}`）：
角色可以声明「这类控件用大字 / 小字」，控件读 `style.text_size` 即可，不再直读
`small_text_size` / `heading_text_size`。

```cpp
const BoxStyle tip = theme.style(StyleRole::Tooltip, ControlState::Normal);
tip.text_size_role == TextSize::Small;   // 角色声明
tip.text_size == theme.small_text_size; // 换算后的像素值
theme.text_size_of(TextSize::Small);    // 控件需要单点小字号时用这个
```

| 令牌 | 值（dark） | 主要消费方 |
|---|---|---|
| `text_size` | 13 | 几乎所有控件；Editor 默认 `ui_text_size=13` |
| `small_text_size` | 11 | Tooltip / 状态栏 / 快捷键 / 小号说明 |
| `heading_text_size` | 15 | Heading 角色 / 窗口/对话框标题 |
| `control_height` | 26 | 按钮 / 输入 / 下拉 / 滑块 / TabBar / 菜单行 |
| `wheel_step` | 40 | `ScrollView` / `ListView` 默认滚轮步长 |
| `row_height` | 24 | 列表行 / 时间轴行 |
| `checkbox_size` | 16 | `Checkbox` / `Radio` |
| `slider_height` | 4 | `Progress` 默认高度（`Slider` 改用 `control_height` 的整块外框） |
| `scrollbar_width` / `scrollbar_min_thumb` / `scrollbar_margin` / `scrollbar_hit_width` | 6 / 20 / 0 / 12 | Overlay 细滚动条；`make_scrollbar_style` 统一约束；轨道用低透明底 |
| `padding` | 8 | 按钮 / 输入 / Card 面板内边距；**Panel/ScrollPanel 默认 Flush 不套外围 padding**，Card/Elevated/Window 或显式 set_padding 才 inset |
| `page_gutter` / `section_gap` / `card_padding` / `control_gap` | 12 / 10 / 10 / 6 | 页面、卡片与控件组间距 |
| `spacing` | 5 | 容器间距 / 控件内元素间距 |
| `inset_shadow_size` | 0 | 默认关闭内阴影 |
| `resize_margin` | 4 | `Window` resize 命中带（`UISystem`） |

## 5. 布局度量（UI-35 引入，非样式）

这些字段由布局代码消费，不进 `StyleRole`；新增样式角色时不要读它们。

| 令牌 | 消费方 |
|---|---|
| `dialog_margin` / `dialog_min_width` / `dialog_min_height` | `DialogHost` |
| `window_min_width` / `window_min_extra_height` / `window_keep_visible` | `Window` |
| `splitter_handle` | 1（布局/视觉 1px hairline；`Splitter` 命中区由 `kMinHitThickness=12` 扩大） |
| `section_inset` | `Section` |

## 6. 策略令牌

| 令牌 | 取值 | 消费方 |
|---|---|---|
| `scroll_mode` | Smooth / Fast / Line | `ScrollView`（未显式覆盖时）、`ScrollState`、`Table` |
| `focus_style` | Outline / Border | `Node::append_focus_ring` |
| `focus_policy` | Keyboard / Always / Never | `Node::focus_visible`、`Dropdown`、`Editor` |
| `focus_thickness` / `focus_offset` | 1 / 1 | `Node::append_focus_ring` |
| `transition_ms` | 120 | `Node::transition_duration` |
| `pixel_snap` | true | `Label`、`Editor` |
| `density` | Compact / Normal / Spacious | `Theme::with_density`（**唯一密度机制**，UI-43） |
| `name` | "dark" / "light" | **显示用途**（About 页）；不参与样式解析 |

## 7. 死令牌已删除（UI-39）

已删除并在 `test_ui_style` 里用对比度/角色断言钉住语义：

| 令牌 | 原状 | 处置 |
|---|---|---|
| `Theme::focus_ring` | 只在 `theme.cpp` 赋值，读取 0 | 删（焦点环实际用 `accent`） |
| `BoxStyle::focus_ring` | 被 `lerp_style` 混合，无人绘制 | 删（`append_focus_ring` 直接读 `accent`） |
| `Theme::slider_fill` | 读取 0 | 删（填充走 `Accent`） |
| `Theme::scrollbar_track` | 读取 0 | 删（轨道走 `Track`） |
| `Theme::radius_large` | 读取 0 | 删（无人使用的档位） |
| `Theme::checkbox_fill` | UI-38 后读取 0（改走 `Accent`） | 删（历史上与 accent 同值） |
| `Theme::panel_padding` | 2；仅构造期使用且不随密度缩放 | 删（与 `padding` 合并，Panel/ScrollPanel 统一走 `padding`） |
| `Theme::name` | 仅供显示（About 页） | **保留**，不参与样式解析 |

### 对比度（UI-39 新增令牌）

`accent_on` = accent 填充上的文字色，由 `test_ui_style::test_accent_on_contrast` 断言：

| 主题 | accent | accent_on | 对比度 |
|---|---|---|---|
| dark | `#6699E8` | `#0B1017` | ≥ 4.5:1 ✓ |
| light | `#2C5FAE` | `#FFFFFF` | ≥ 4.5:1 ✓ |

修复前 `Accent` 角色把文字色硬编码为 `#0F1419`，浅色主题只有 **3.74:1**（不达 WCAG AA 4.5:1）。

## 8. UI-40 收敛结果

| 原现象 | 位置 | 现在 |
|---|---|---|
| 标题栏底色借 `button_hover`、边框手写 `emphasized ? accent : elevated_border` | `window.hpp` | **`Chrome` 角色**（`Checked` = 活跃/聚焦） |
| 滚动条滑块直读 `scrollbar_thumb`，轨道走 `Track` | `scroll_view.cpp`、`list_view.hpp` | **槽 `Track:Normal` / 滑块 `Thumb`**（UI-46：借用 `Track:Hovered` 会被同帧的槽请求覆盖，滑块看不见） |
| 勾选框体直读 `checkbox_bg/border` + hover 三元式 | `checkbox.hpp`、`radio.hpp` | **`Input` 角色**（与 TextInput 同口径），两令牌已删 |
| 手柄 `mix_color(handle, accent, 0.15/0.35)` | `slider.hpp` | 历史：曾用 `Knob` 角色；现 Slider 为 ImGui 形态（外框 + 竖 grab + 数值常显），grab 走 `Accent` |
| Panel hover 边框三元式 | `panel.hpp` | **`Surface:Hovered`** |
| 行选中叠 `accent` 半透明 | `table.hpp`、`tree_view.hpp` | **`RowSelected` 角色**（使用 `selection_bg` 实色） |
| 输入框/下拉的 `is_focused() ? accent : border` | `text_input.hpp`、`dropdown.hpp` | **`Input:Checked`** |
| 已有 `BoxStyle` 却仍直读文字色 | `drag_float` / `color_input` / `text_input` / `table` / `tree_view` / `window` / `collapsible_header` | 统一取 `style.text` |

### 量化

| 指标 | UI-40 前 | 现在 |
|---|---|---|
| 颜色类令牌直读（21 个令牌合计） | 129 | **76（−41%）** |
| 手写状态三元式（`is_hovered() ? ControlState`） | 6 | **0** |
| 控件内手写 `mix_color`（角色色） | 3 | **0** |
| 样式角色 | 8 | **11**（+Chrome / RowSelected / Knob） |
| `ControlState` | 4 | **5**（+Checked） |

剩余 76 处的构成：`accent` 18（焦点环、播放头、时间轴选框、Tab 下划线、拖动环——都是 accent 语义本身）、
`text*` 12（无 `BoxStyle` 上下文的散点）、其余为 `panel_border` / `splitter` / 度量类令牌。
强行再抽象会变成“角色里只剩一个令牌”的反向复杂度。

## 8b. UI-43 密度与状态语义

| 项 | UI-43 前 | 现在 |
|---|---|---|
| 密度机制 | 两套（`Theme::with_density` + `Editor::kDensity` 表，数值不一致） | **只有 `Theme::with_density`** |
| `Row:Disabled` | 无定义（落到 default） | 填充 = `button_disabled`、文字 = `text_disabled` |
| `MenuItem:Disabled` | 填充透明、文字直读令牌 | 填充透明、文字/字号走 `MenuItem` 角色 |
| 选中行 | 控件内手叠 `accent*0.28` | `RowSelected` 角色（`selection_bg` 实色） |
| 验收 | — | `test_ui_style::test_state_coverage` 逐主题断言各状态互不相同 |

## 8c. 语义色

语义色与 `StyleRole` 正交：`StyleRole` 决定控件结构，`Tone` 只表达状态含义。

```cpp
enum class Tone { Success, Warning, Danger };
enum class ToneEmphasis { Text, Soft, Solid };
```

每个 `ToneColors` 提供 `text / soft / border / solid / on` 五个令牌，通过
`Theme::tone_style(tone, emphasis, state)` 解析。`Info` 复用 `accent`，`Neutral` 复用 `text`。

| 用途 | 示例 |
|---|---|
| `ToneEmphasis::Text` | 状态文字、图标、内联校验提示 |
| `ToneEmphasis::Soft` | badge、banner、toast、错误输入提示底 |
| `ToneEmphasis::Solid` | 删除确认、覆盖文件等高强调操作 |

规则：

- 不整块染色，错误/成功只作用于状态点和相关文本
- 不只靠颜色，状态文字或图标必须同时存在
- 普通选中、焦点、进度继续用 `accent`
- 禁用态统一回落到 `text_disabled` / `button_disabled`

状态栏通过 `ToneDot` + `Label::set_text_tone()` 使用语义色；项目脏标记使用
`Tone::Warning` 点，不再只靠项目名后的 `*`。
## 8d. Zed-like 视觉升级（默认主题）

- 中性灰黑底：`window_bg=#111214`、`panel_bg=#17191C`、`elevated=#212429`、`chrome_bg=#1C1F23`
- 低饱和蓝 accent `#6699E8`；选中 `selection_bg=#2F4058`；语义色整体降饱和
- docked 面板/ScrollPanel 默认 `SurfaceStyle::Flush`：直角、无边框、无外围 padding；Card=4px 圆角+细边框+主题 padding；Elevated/Window=6px 圆角；`None` 用于窗口内嵌页透明底（ExportDialog/SettingsWindow/DebugWindow）
- `Splitter` 从 6px 实心槽改为 1px hairline（命中区 12px）；`MenuBar`/toolbar/status 与各面板头部用 `chrome_bg` 贴边底 + hairline 分隔
- 弹出菜单/Dropdown 列表用 `elevated`/`elevated_border` 浮层底；Timeline/PreviewRuler 去掉 docked 外框 修正刻度线颜色；Scene 树关闭斑马纹
- 已删除 `EditorSettings::rounded_style` / 设置持久化 `rounded` / Settings 的 Style 下拉 / `COSINE_EDITOR_ROUNDED`

### 第二阶段（UI 基础件 → 产品）

- 派生尺寸令牌：`panel_header_height=30`、`toolbar_height=32`、`status_height=24`、`property_row_height=28`、`window_title_height=32`；`shadow_color`/`shadow_offset_y`/`shadow_spread` 用多层外扩圆角矩形近似轻阴影
- `ButtonVariant`：Secondary（默认）/ Primary（accent）/ Ghost（透明底）/ Danger（语义红 solid）；`Dialog::add_action(primary)` 自动切 Primary，危险动作显式 `Danger`
- Checkbox 选中 = accent 整框 + 勾形；Radio 选中 = accent 圆形 + 中心点；Slider = 细轨道 + accent 进度 + 圆形 Knob（2px 端留白）；DragFloat/ColorInput 统一 Input 边框 + 1px focus ring，DragFloat 可隐藏内嵌 label 用于 property grid
- TabBar 水平 = 透明底 + 底部 2px accent 线；竖向 = sidebar list（selected 淡 selection_bg + 左侧 accent 条）；MenuBar active 标题下方 accent 线；Menu/Dropdown/Tooltip/Window/Dialog 带轻投影，Dropdown 当前项带勾形
- Window 标题栏固定下限 32px + 控制图标 hover 底 + 标题底部 hairline；Dialog 标题/按钮区固定 footer 分隔线；Tooltip 同投影规则
- 统一 `PanelHeader`（标题 muted + 左右 10 padding + 30px 高）；Scene/Properties/Preview/Timeline 共用；Toolbar 分组用 1px 分隔条；StatusBar 分三段 + 1px 分隔
- Scene 树：indent guide + hidden/locked 小标记 + root muted；Timeline：ruler 深一档底/时间轴刻度 muted/轨道交替底/selected 行 selection_bg/关键帧选中 halo + 5.5px 菱形/播放头三角 handle + 拖动时间气泡；SceneView：主次网格 + 深色填充/accent 描边控制点与旋转柄
- Inspector property grid：左侧 104px muted label + 右侧 DragFloat，行高 `property_row_height`，Section 标题 muted + hairline，Reset Transform 改 Ghost 按钮
- SettingsWindow/ExportDialog/ResourceBrowser 密度收敛到 13px body + 28px 行高；ExportDialog 字段分 Output/Advanced/Encoding/Audio/Color/Metadata 六组，进度/结果/按钮移入窗口固定 footer，按钮分 Primary/Secondary/Ghost
- 回归扫描：`test_example_conventions` 禁止产品层回流旧硬编码颜色/尺寸；新快照 `ui_style_snapshot` scene `0xbb28c064` / light `0x658ec199`

## 9. 复查命令

```bash
# 颜色令牌直读（UI-40 后应 <= 80）
for t in accent text text_disabled panel_bg panel_border; do grep -rhoE "\bt\.$t\b" src/ui | wc -l; done
# 死令牌（应为 0）
grep -rnw 'slider_fill\|scrollbar_track\|checkbox_fill\|checkbox_bg\|checkbox_border\|scrollbar_thumb\|radius_large' src | grep -v theme
# 手写状态三元式（应为 0）
grep -rn 'is_hovered() ? ControlState' src/ui | wc -l
# 快照（深/浅两套）
ctest -R ui_style_snapshot --output-on-failure
```
