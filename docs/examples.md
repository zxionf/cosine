# 示例（examples/）

示例是 `Application` 的最小外壳：**建树 + `app.run(每帧回调)`**，主循环只在
`Application::run()` 里存在一份。构建产物在 `build/examples/`。

```bash
cmake --build build -j
cd build/examples && ./ui_demo
```

> 对外演示与打包用的是产品本体 `build/src/cosine/cosine`（见 `packaging.md`），
> 示例只用于开发期验证具体子系统。

## 通用约定

### 所有示例共享的环境变量

| 变量 | 取值 | 影响 |
|---|---|---|
| `COSINE_ASSET_DIR` | 目录路径 | 覆盖 `assets/` 查找根；用于从任意 cwd 运行或指定外部资源 |
| `COSINE_CJK_FONT` | 字体文件路径 | 指定生成图集用字体；缺省时按系统字体列表探测，全部失败则回退 `assets/fonts/default8.png` |
| `COSINE_CJK_FONT_FACE` | 整数 | TTC/OTC 集合内的 face 索引；选错会导致字形错位或加载失败 |
| `COSINE_UI_SCALE` | `auto` 或 `0.25`–`4` | UI 逻辑像素相对 framebuffer 的缩放比。`auto` 跟随 `framebuffer/window` 比值；数值按倍数放大（2 = 界面整体放大两倍，字形按 `字号×倍数` 重新栅格化，不会糊）。默认 1.0 |
| `COSINE_EXIT_AFTER` | 秒（浮点） | 运行到该秒数后正常关窗退出（走析构，释放 Vulkan 资源）。由 `Application::run()` 统一处理，所有示例都生效 |
| `COSINE_EXPORT_PNG` | 输出路径 | 由示例自己实现（`app.save_png()`）：完成一次布局后离屏渲染并退出 |

冒烟建议（正常退出，不要用 `timeout` 强杀，否则会跳过析构）：

```bash
cd build/examples
COSINE_EXIT_AFTER=3 ./font_lab 2>&1 | grep -Ei 'VUID-|validation (error|warning)'
```

计数应为 0。

---

## ui_demo — UI 展示台（广度 + 深度）

分区式展示台：第一行菜单/开关，**第二行标签页（每区一个 tab）**，下方内容区 + 底部指标。
**注册表驱动**：新增内容只需在 `demo.cpp` 的注册表里加一条 `{id, title, summary, build}`，
外壳（顶栏/标签页/状态栏）不需要改。

```bash
./build/examples/ui_demo
COSINE_DEMO_SECTION=layout ./build/examples/ui_demo          # 直接打开某个分区
COSINE_EXPORT_PNG=shot.png COSINE_DEMO_SECTION=data ./build/examples/ui_demo
# 分区内容超过一屏时，导出比窗口更大的画面（便于截图归档）
COSINE_EXPORT_SIZE=1360x1400 COSINE_EXPORT_PNG=tall.png COSINE_DEMO_SECTION=icons ./build/examples/ui_demo
```

### 文件结构（可扩展点）

```text
examples/ui_demo/
├── main.cpp              装配：Application + demo::create() + app.run()
├── demo.hpp              分区/外壳类型、MTSDF 图集持有、构建辅助（hint/row/group/gap）
├── demo.cpp              外壳构建 + 分区注册表 + 主题/DPI/状态栏
└── sections/
    ├── sections.hpp      各分区 build 函数声明（扩展点 ①：加声明）
    ├── basics.cpp        概览 / 基础控件 / 输入控件 / 文本与字体
    ├── layout.cpp        布局 / 容器与视图
    ├── data.cpp          数据视图（Table / TreeView / FileBrowser）
    ├── overlay.cpp       浮层与模态 / 媒体与时间
    └── icons.cpp         图标（MTSDF 图集：尺寸阶梯 / 染色 / 降级）
                          （扩展点 ②：实现 build_xxx；③：在 demo.cpp 注册）
```

分区是**懒构建**的：首次点开某个标签页才建树，之后靠页签切换，切回时保留各自的滚动位置、
输入内容与选中状态（页内没有可折叠分组）。

### 分区一览

| 分区 | 覆盖内容 |
|---|---|
| 概览 | 设计说明、操作方式表、运行指标 |
| 基础控件 | Button（含禁用）/ Checkbox / Radio + RadioGroup / Tag / ColorRect / Spacer / Progress（确定 + 不确定） |
| 输入控件 | TextInput（单行/多行）、DragFloat（范围/精度/后缀）、Slider、ColorInput（调色板）、Dropdown，均带联动回显 |
| 文本与字体 | Heading 1–3 / Paragraph 换行 / 三种对齐 / 单行省略 / 字号滑杆实时重栅格化 |
| 布局 | Vbox 主轴对齐四态、flex_grow 与百分比对比、aspect_ratio、Grid、Wrap、绝对定位 + z_index |
| 容器与视图 | TabView（多页 + 空页）、嵌套卡片（Panel，不可折叠）、Splitter（可拖分栏）、ScrollPanel（独立滚动） |
| 数据视图 | Table（弹性列/斑马纹/选中/滚动）、TreeView（展开/选中/键盘）、FileBrowser（只读目录） |
| 浮层与模态 | Window（拖动/8 向 resize/自带折叠按钮）、模态 Window、Dialog + show_dialog、下拉与 Tooltip 的层叠 |
| 媒体与时间 | Image 占位与 Fit 三态、PreviewRuler 拖动定位、色板随主题变化 |
| 图标（MTSDF） | 同一份距离场图集在 16/24/32/48/64px 下的清晰度；**A 通道描边**（单色加粗 / 双色描边，宽度是像素量）；顶点色染色与半透明；图标+文字组合；图集缺失时的降级方块 |

> 图标走 `kind=3`（MTSDF 采样），不是位图拉伸：`SdfAtlas` 加载
> `assets/sdf/ui_icons.{png,json}`，上传到**最后一个图片槽**（kMaxImageSlots-1），
> 与业务图片互不抢占。图集由 `tools/mtsdf_gen` 烘焙，见下文。

### 顶栏能改什么（深度）

| 开关 | 作用 |
|---|---|
| 暗/亮 | `UIRoot::set_theme` 全树刷新（样式过渡按新 revision 重建） |
| 密度 | Compact / Normal / Spacious，字号与控件高度一起缩放 |
| 焦点 | `FocusPolicy`：Keyboard / Always / Never（用 Tab 观察焦点环差异） |
| 主题菜单 | 圆角开关、过渡开/关、UI 缩放 0.75×–1.5×（DPI 与字形重栅格化） |
| 视图菜单 | 直接跳转分区（带数字提示），与第二行标签页等价 |

### 状态栏

每帧刷新：当前分区 · fps · 帧耗时 · draw call · 顶点数 · 焦点控件名 · 悬停控件名 · 最近一次交互反馈。
名称取自 `Node::semantics()`，可直接看到语义投影的结构。

---

## graphics_demo — 图形绘制实验台（不依赖 UI）

只通过 `RenderBackend` + `FontAtlas` 画图：没有控件树、没有布局引擎、没有主题。
用来实验**基本图形绘制能力**与**缩放**，是 UI 层之外最小的一条「绘制 → 上屏」链路。

```bash
./build/examples/graphics_demo
COSINE_START_PAGE=curves ./build/examples/graphics_demo        # 直达某一页
COSINE_EXPORT_PNG=shot.png ./build/examples/graphics_demo      # 离屏导出
COSINE_EXPORT_SCALE=2 COSINE_EXPORT_PNG=shot2x.png ./build/examples/graphics_demo  # 2× 超采样
```

### 结构（都在 `examples/graphics_demo/`）

| 文件 | 职责 |
|---|---|
| `camera.hpp` | 纯数学：`screen = world * zoom + pan`；`zoom_at(anchor)` 锚点不动；`fit()` 适配内容 |
| `canvas.{hpp,cpp}` | 立即模式画布：世界坐标图元 → 顶点，实现 `graphics::Drawable`（窗口帧与 `capture()` 都能用） |
| `scene.{hpp,cpp}` | 页注册表 + 当前页绘制（背景 / 参考线 / 选中页）+ 屏幕空间 HUD |
| `pages/` | 每页一个 `.cpp`（`shapes` / `lines` / `curves` / `text` / `batching` / `sdf` / `gpu_resources` / `font_atlas`） |
| `util.hpp` | 各页共用的色板、格式化文本、曲线采样 |
| `sdf.{hpp,cpp}` | 距离场数学（圆 / 圆角矩形 / 覆盖率），与绘制无关，可单独测试 |
| `demo.{hpp,cpp}` | 交互外壳：相机、输入、每帧只画当前页、离屏导出 |
| `main.cpp` | 建窗口 + 跑 `Demo` |

依赖边界（`test_graphics_demo` 里有断言）：
`examples/graphics_demo` 及其子目录不 `#include "ui/..."`，也不 `#include "backend/vulkan/..."`。

### 新增一页

1. 在 `pages/` 下加一个 `.cpp`，实现 `void build_xxx(Canvas&, const SceneOptions&, float time)`；
2. 在 `pages/pages.hpp` 里声明它；
3. 在 `scene.cpp` 的 `registry()` 里加一条 `Page`（id / title / 可选 hint / 内容包围盒 / build）。

`pages/` 用 CMake glob，不需要改 CMake 文件；`demo` 外壳和画布也不用改。

一帧只构建**当前页**：`draw_scene()` 先画背景与参考线，再调用 `page_at(options.page).build()`，
其它页既不构建也不进 `DrawList`（`test_graphics_demo` 断言了「非当前页不产生顶点」）。

### 八个页

| 页 | id | 覆盖内容 |
|---|---|---|
| 基本图元 | `shapes` | 色板、半透明叠加（预乘 alpha）、圆/环/圆角/三角/描边/渐变、圆角半径与描边宽度阶梯 |
| 线段与描边 | `lines` | 线宽阶梯、虚线、折线、400 点正弦、细线屏幕宽度下限 |
| 曲线与细分 | `curves` | 二次/三次贝塞尔（8/24/96 段叠加）、玫瑰线、阿基米德螺旋、多边形近似圆 |
| 文字 | `text` | 字号阶梯、`text_width()` 右对齐、多行、96px 特写 |
| 批处理与裁剪 | `batching` | N×N 方块（顶点变多而 draw call 不变）、三张带 clip 的卡片、不裁剪对照组 |
| SDF 对照 | `sdf` | 同一圆角矩形 / 圆：几何细分 vs 逐格 SDF 覆盖率；距离场热图（蓝内/红外/白等值线）；CSG 并/交/差；半径参数化 |
| GPU 图像资源 | `gpu` | 后端当前绑定的 16 个纹理槽：尺寸 / 显存占用 / 用途，并把每个槽的图像本身画出来 |
| 字体图集 | `font` | 图集实时状态、整张预览、左上角 10×10 texel 放大、单字形 UV 放大、行框/基线度量、字号 → 栅格对照 |

### GPU 图像资源页

数据来自 `RenderBackend::texture_resources()`（后端无关的 `graphics::TextureResource`）：

| 槽 | 内容 |
|---|---|
| 0 | 1×1 白（UNORM），纯色图元与 HUD 底板共用 |
| 1 | 字体图集（2048×2048 RGBA8），字形覆盖率 |
| 2..15 | 用户图片：`Renderer::upload_texture(i, w, h, RGBA8)`；空槽绑定 8×8 棋盘占位 |

示例启动时把 `assets/sdf/ui_icons.png`（MTSDF 图标图集）传到图片槽 0（即纹理槽 2），
所以这页能看到一张真正由程序上传的图。画图用的是新增的 `Canvas::image(pos, size, slot, uv0, uv1)`：
换槽就是换批次键，因此列表 / 每张预览都对应真实的 descriptor 绑定。

### 字体图集页

槽 1 的内容单独一页（数据来自 `PageContext::atlas`）：状态表（尺寸 / 字形数 / 用量 / `pixel_ratio` /
度量 / `revision`）、行框与基线示意、字号阶梯、整张预览、texel 放大、单字形 UV 放大。
页内用到的字号会真的把字形栅格化进图集，所以数字会随首次打开上升（同一页内用一份快照）。

### 页 6 的结论（SDF 对照）

两种策略都是近似，代价不同：

| | 几何细分 | CPU 逐格 SDF |
|---|---|---|
| 分辨率 | 由段数决定，放大后看到折线 | 由采样预算决定（≤ 96×72 格），放大后看到阶梯 |
| 顶点数 | 固定（与形状复杂度相关） | 固定预算（与形状复杂度无关） |
| 组合形状 | 需要布尔运算/额外几何 | 只是 `min` / `max`（并/交/差） |
| 抗锯齿 | 靠几何或 MSAA | 覆盖率 = `clamp(0.5 - d/step)` 自带 |

真正的 **GPU SDF** 在 fragment 里按像素算距离，与 zoom 无关（分辨率无关）。
这个示例不引入额外 shader：用 CPU 采样把两种近似的差别摆出来，
所以缩放时能直接看到「几何段数」与「采样预算」两种限制的样子。

### 缩放怎么工作

- **滚轮**以光标为锚点缩放：锚点下的世界坐标保持不动（`Camera::zoom_at`）。
- 世界图元经相机变到逻辑坐标；**线宽、字号、圆角半径、圆的段数**都按缩放后的屏幕尺寸重算
  （线宽下限 0.75px，圆的段数 12–180 自适应）。
- **屏幕空间**的 HUD 不受缩放影响（`screen_rect` / `screen_text`），始终贴着窗口边。
- 网格在步长小于 3px 时自动隐藏，放大后才出现细线。

### 操作

| 输入 | 作用 |
|---|---|
| 滚轮 | 以光标为锚点缩放 |
| 左键拖动 | 平移 |
| `0` | 适配内容（`Camera::fit`） |
| `+` / `-` | 以视口中心缩放 |
| `1`–`8` | 切页 |
| `←` / `→` | 上一页 / 下一页（循环） |
| `G` / `H` | 网格 / HUD 开关 |
| `D` | 切换「动态字号」（本示例默认关）：关 = 全部放大基准字形，开 = 每档字号单独栅格化 |
| `[` / `]` | batching 页的网格密度（4–24） |
| `Esc` | 退出 |

### 本示例专属环境变量

| 变量 | 取值 | 影响 |
|---|---|---|
| `COSINE_START_PAGE` | 页 id（如 `curves`） | 启动直达该页 |
| `COSINE_FONT_DYNAMIC_SIZES` | `0` / `1`（本示例默认 0） | 动态字号开关：0 = 全部放大基准字形（就近采样），1 = 每档字号单独栅格化 |
| `COSINE_EXPORT_SCALE` | 浮点，默认 1 | 离屏导出的超采样倍数（像素 = 逻辑 × 倍数），用于看细节 |

> 这个示例的 `COSINE_EXPORT_PNG` 自己调 `RenderBackend::capture()`，
> 不走 `app.save_png()`（那条路径渲的是 UI 树）。

---

## SDF：圆角与图标怎么抗锯齿

工程只有一条抗锯齿路线：**把距离交绘 fragment**。`ui.slang` 按顶点上的
`kind` 分支，一个 pipeline 跑完所有图元：

| kind | 图元 | 做法 | 顶点数 |
|---|---|---|---|
| 0 | 色块 / 文字 / 位图 | `color * texture(uv)` | — |
| 1 | 圆角矩形 / 胶囊 | 局部坐标 + 半尺寸 + 半径 → `sd_rounded_box` | 1 quad |
| 2 | 圆角环（边框 / 焦点环） | 外框与内框距离求交 | 1 quad |
| 3 | MTSDF 图集图标 | `median(RGB)` 重建距离 | 1 quad |

覆盖率统一是 `saturate(0.5 - d / fwidth(d))`，并**同时乘进 rgb 与 alpha**
（预乘管线，半透明叠加不会发亮）。因为顶点已是逻辑坐标、投影会整体放大，
`fwidth` 给的就是「每物理像素」的距离变化 —— 换 DPI 不需要额外参数。

### 图标图集（MTSDF）

```bash
# 烘焙（开发期工具，不进产品；依赖 msdfgen，走 FetchContent）
./build/tools/mtsdf_gen --out assets/sdf/ui_icons --cell 96 --padding 8 --px-range 6
# → ui_icons.png (512×512 RGBA8 UNORM) + ui_icons.json
```

- **格式必须是 UNORM**，不能是 sRGB：距离是数据，走 sRGB 解码会被 gamma 扭曲。
- `px_range` 决定 **A 通道的有效范围（±px_range/2 像素）**，也就是描边/发光的最大宽度；
  当前 8（±4px）。要更粗的描边就加大 `--px-range` 重新烘焙。
- RGB = MSDF（保尖角），A = 真 SDF（平滑外扩）。`Icon::set_outline(N)` 走 A。
- `margin = padding + px_range` 会写进 JSON；`SdfAtlas::icon_uv()` 用它只取内容区，
  否则图标会按「cell 含空环」的比例被画小一圈。
- 生成器带方向自检（中心应在内、四角应在外），不一致就反向轮廓重烘。
- 新增图标 = 在 `tools/mtsdf_gen/main.cpp` 的 `kIcons` 加一条
  （形参是 `msdfgen::Shape&`，内置几何或以后接 SVG）→ 重新烘焙 → 提交 PNG+JSON。

---

## font_lab — 字体实验室

字形与排版实验台：左侧一列控件，右侧大字号字符串预览。

```bash
./build/examples/font_lab
COSINE_EXPORT_PNG=font_lab.png ./build/examples/font_lab
```

### 内容分区

- 字号：`Slider` + `DragFloat`，范围 8–256，实时反映到预览。
- 字符串：`TextInput` 编辑预览文本；字符输入框改单个字形。
- 度量与调试：`COSINE_TEXT_DEBUG` 打开字形框 / 行框 / 基线 / advance；
  `COSINE_TEXT_SNAP=0` 关闭像素对齐以观察亚像素差异。
- 右侧 `ScrollPanel` 内是 `Label` 大字号预览，随字号与文本即时重排。

### 本示例专属环境变量

| 变量 | 取值 | 影响 |
|---|---|---|
| `COSINE_TEXT_DEBUG` | 任意非空 | 启动即打开字形框 + 行框 + 基线 + advance |
| `COSINE_TEXT_SNAP` | `0` / 其他 | `0` 关闭像素对齐，绘制原点保留小数；其他值（或缺省）保持对齐 |
| `COSINE_EXPORT_PNG` | 输出路径 | 离屏渲染为 PNG 并退出 |

---

## multi_window — 多窗口验证（P2）

一个 `VkDevice` 驱动 N 个窗口，每个窗口一棵独立 UI 树（标题 + 进度条）。

存在的意义是目视验证渲染层的归属边界：

- **设备级共享**：`VulkanContext` / `VulkanResources` / `FontAtlasOwner`（16MB 字体图集只有一份）
- **每窗口独立**：`Surface` / `SwapChain` / `FrameLoop` / `Renderer` / `UIRoot` / `DisplayScale`

各窗口的进度条相位独立推进 —— 如果隔离破了，两条会同步；如果字体没共享，显存会涨 N 倍。

```bash
./build/examples/multi_window                     # 2 个窗口
COSINE_WINDOWS=3 ./build/examples/multi_window    # 3 个（上限 8）
COSINE_EXIT_AFTER=3 ./build/examples/multi_window # 冒烟
```

契约由 `test_multi_window` 锁住（断言地址相同/不同）。

---

## moss — 手写冒烟用例

最小手工验证程序（约 50 行）：一个 `Window` → `Panel` → `ScrollView` → `ColorRect` 的嵌套，
用来快速确认「构建 → 布局 → 绘制」链路和主题参数（圆角关闭、焦点环常显、2× 缩放）。

```bash
./build/examples/moss
COSINE_EXIT_AFTER=2 ./build/examples/moss
```

它不是验收对象，改动 UI 核心后手动跑一眼即可。

---

## 构建与冒烟速查

```bash
# 全部示例
cmake --build build -j

# 逐个冒烟（正常退出 + 校验错误计数）
for ex in ui_demo graphics_demo font_lab multi_window moss; do
  (cd build/examples && COSINE_EXIT_AFTER=2 ./$ex 2>&1 \
     | grep -Ei 'VUID-|validation (error|warning)' && echo "$ex: 有校验问题" || echo "$ex: ok")
done

# 高 DPI 下检查字形清晰度与命中位置
COSINE_UI_SCALE=2 COSINE_EXIT_AFTER=3 ./build/examples/font_lab

# 离屏导出（不需要窗口内容正确也能看出布局问题）
COSINE_EXPORT_PNG=/tmp/shot.png ./build/examples/font_lab
```
