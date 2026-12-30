# 示例（examples/）

示例是 `Application` 的最小外壳：**建树 + `app.set_overlay()` + `app.run(每帧回调)`**，主循环只在
`Application::run()` 里存在一份。构建产物在 `build/examples/`。

> 回调只改状态不画：3D 用 `app.set_scene3d(scene)` 交给引擎（每帧），
> 2D 叠加层用 `app.set_overlay(&hud)`（一次）。
> 这样引擎能脱离回调重画（拖动缩放时 Windows 的 `WM_PAINT` 路径）—— 详见 `SPEC.md`。

```bash
cmake --build build -j
cd build/examples && ./ui_demo
```

> 对外演示与打包用的是产品本体 `build/src/cosine/cosine`，
> 示例只用于开发期验证具体子系统。

## 通用约定

### 所有示例共享的环境变量

| 变量 | 取值 | 影响 |
|---|---|---|
| `COSINE_ASSET_DIR` | 目录路径 | 覆盖 `assets/` 查找根；用于从任意 cwd 运行或指定外部资源 |
| `COSINE_CJK_FONT` | 字体文件路径 | 指定生成图集用字体；缺省时按系统字体列表探测，全部失败则回退 `assets/fonts/default8.png` |
| `COSINE_CJK_FONT_FACE` | 整数 | TTC/OTC 集合内的 face 索引；独立生效（可单独设置而不设 `COSINE_CJK_FONT`）；选错时跳过不可用字体继续尝试候选 |
| `COSINE_UI_SCALE` | `auto` 或 `0.25`–`4` | UI 逻辑像素相对 framebuffer 的缩放比。`auto` 跟随 `framebuffer/window` 比值；数值按倍数放大（2 = 界面整体放大两倍，字形按 `字号×倍数` 重新栅格化，不会糊）。默认 1.0 |
| `COSINE_EXIT_AFTER` | 秒（浮点） | 运行到该秒数后正常关窗退出（走析构，释放 Vulkan 资源）。由 `Application::run()` 统一处理，所有示例都生效 |
| `COSINE_EXPORT_PNG` | 输出路径 | 由示例自己实现（`app.save_png()`）：完成一次布局后离屏渲染并退出 |
| `COSINE_WINDOW_BACKEND` | `auto` / `glfw` / `win32` | 桌面窗口后端选择 缺省 `auto`（GLFW）；Windows 可切原生 Win32 后端 |

编辑器（产品）专用诊断/自动化环境变量见 `docs/ci.md`；常规编辑/导出/设置操作均在 UI 中完成。

冒烟建议（正常退出，不要用 `timeout` 强杀，否则会跳过析构）：

```bash
cd build/examples
COSINE_EXIT_AFTER=3 ./font_lab 2>&1 | grep -Ei 'VUID-|validation (error|warning)'
```

计数应为 0。

---

## ui_demo — UI 控件总览

三标签页展示：控件页只放可交互控件 布局页放文本 媒体 容器和布局 浮层页放窗口/对话框/提示入口。顶部主题/调试菜单 底部指标栏。

```bash
./build/examples/ui_demo
COSINE_DEMO_SECTION=layout COSINE_EXPORT_PNG=shot.png ./build/examples/ui_demo
```

文件结构：

```text
examples/ui_demo/
├── main.cpp              装配：Application + demo::create() + app.run()
├── demo.hpp              外壳类型、MTSDF 图集持有、构建辅助
├── demo.cpp              三标签 TabView 外壳 + 主题/DPI/状态栏
└── sections/
    ├── sections.hpp      build 声明
    ├── help.hpp          悬停提示：HelpT<T> 一次虚函数覆写
    ├── gallery.cpp       控件页：基础 输入 数据
    ├── layout_page.cpp   布局页：文本 媒体 容器 布局
    └── overlay_page.cpp  浮层页：Window / Dialog / Menu / Dropdown / DebugWindow
```

`COSINE_DEMO_SECTION=widgets|layout|overlays` 可直达对应标签页。
`COSINE_DEMO_DEBUG`、`COSINE_DEMO_DEBUG_TAB` 仍可用。
`COSINE_DEMO_POINTER=x,y` 在离屏导出前派发一次鼠标移动 用来截取悬停提示等交互态。

### 悬停提示

`Node::semantics_help()` 返回纯文字（空表示没有） 富内容由宿主提供：

```cpp
// 控件侧：模板子类 一次覆写 不给 Node 加字段
auto slider = demo::help<ui::Slider>("Drag to change value", 220.0f);

// 宿主：文字来自 semantics_help 返回 nullptr 则回退纯文字
demo.set_hover_help_factory([](ui::Node& hovered) -> std::unique_ptr<ui::Node> {
    return make_rich_help(hovered);
});
```

`ui::HoverHelpHost` 每帧驱动 延迟显示 两种定位：
`Follow` 贴光标右下（默认）/ `Anchor` 贴控件下方 都带越界翻转与 viewport 夹取。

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
| GPU 图像资源 | `gpu` | 后端当前占用到的纹理槽：尺寸 / 显存占用 / 用途，并把每个槽的图像本身画出来 |
| 字体图集 | `font` | 图集实时状态、整张预览、左上角 10×10 texel 放大、单字形 UV 放大、行框/基线度量、字号 → 栅格对照 |

### GPU 图像资源页

数据来自 `RenderBackend::texture_resources()`（后端无关的 `graphics::TextureResource`）：

| 槽 | 内容 |
|---|---|
| 0 | 1×1 白（UNORM），纯色图元与 HUD 底板共用 |
| 1 | 字体图集（2048×2048 RGBA8），字形覆盖率 |
| 2 | 8×8 占位棋盘：空槽与失效句柄采样它 |
| 3..255 | 用户图片：`Renderer::create_texture(w, h, RGBA8, format, wrap)` |

这一页只列「当前占用到的槽」（系统槽 + 已上传的图片），不是 256 行空表。

示例启动时把 `assets/sdf/ui_icons.png`（MTSDF 图标图集）传成一个普通图片槽（槽 3），
所以这页能看到一张真正由程序上传的图。画图用的是 `Canvas::image(pos, size, handle, uv0, uv1)`：
换纹理句柄就是换批次键，因此列表 / 每张预览都对应真实的采样。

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

## ime_lab — IME preedit / commit 实验台

单行/多行 `TextInput` 的真实输入法测试入口：点击输入框后切换系统输入法，组合串以强调色+下划线绘制并随光标移动候选窗，确认后提交为最终文本。

```bash
./build/examples/ime_lab
COSINE_WINDOW_BACKEND=win32 COSINE_EXIT_AFTER=3 ./build/examples/ime_lab
COSINE_IME_PREEDIT=ni COSINE_EXPORT_PNG=ime.png ./build/examples/ime_lab
```

- 默认走 GLFW 后端（Windows 下子类化 HWND 接 `WM_IME_*`）；`win32` 后端是原生 WndProc 实现
- `COSINE_IME_PREEDIT` 仅在 `COSINE_EXPORT_PNG` 路径里注入合成 preedit 用于离屏核对
- 非 Windows 后端未接平台 IME，可用合成 `ImePreedit/ImeCommit` 事件验证 UI 部分

---

## cube — 三维旋转立方体

三轴自转 + 透视投影的立方体。**同时提供 GPU 3D 管线与 CPU 参照两条路径**，按键 `G` 切换。

- **GPU 路径（默认）**：`Renderer::draw_scene3d()` → `scene3d.slang` + 真深度测试 + 背面剔除。
  深度附件随交换链图像创建，UI 批叠在其上（UI 管线的深度测试是关的）。
  线框也走 3D 管线（`Scene3D::lines` → line-list 拓扑 + 深度测试），
  所以被面挡住的棱会自动隐掉，不需要在 CPU 侧算可见面。
- **CPU 路径**：三轴旋转（Rz·Ry·Rx）→ 透视投影 → 背面剔除 → 按视图空间深度排序 → 2D 三角形。
  立方体是**凸体**，剔除 + 画家算法是精确解，因此可以和 GPU 路径逐像素对拖（`test_example_cube`
  用解析式锁住了可见面数 = 三对面法线 z 分量非零的个数）。

两条路径共用同一个 `Camera`/姿态，所以切 `G` 时画面应该完全重合。

```bash
./build/examples/cube
COSINE_EXIT_AFTER=2 ./build/examples/cube                 # 冒烟
COSINE_EXPORT_PNG=/tmp/cube.png ./build/examples/cube    # 离屏导出（走 GPU 路径）
COSINE_EXPORT_DELAY=2.0 COSINE_EXPORT_PNG=... ./build/examples/cube   # 导出前先跑 2 秒
COSINE_CUBE_CPU=1 COSINE_EXPORT_PNG=... ./build/examples/cube         # 导出 CPU 参照
```

按键：`Space` 暂停 / `R` 重置 / `W` 线框 / `H` HUD / `G` 切 GPU/CPU / 左键拖动旋转 / `Esc` 退出。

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

最小手工验证程序（约 80 行）：一个 `Window` → `Panel` → `ScrollView` → `ColorRect` 的嵌套，
外加 `TabView` / `TreeView` / `DebugWindow`，
用来快速确认「构建 → 布局 → 绘制」链路和主题参数（圆角关闭、焦点环常显、2× 缩放）。

```bash
./build/examples/moss
COSINE_EXIT_AFTER=2 ./build/examples/moss
```

它不是验收对象，改动 UI 核心后手动跑一眼即可。

---

## shading — 调试着色（法线 / 深度 / uv）

同一个场景（球 / 环面 / 胶囊 / 盒子 / 体素浮岛）按 `1`~`5` 切着色模式：

| 键 | 模式 | 片元输出 |
|---|---|---|
| `1` | Lambert | `color * (0.38 + 0.72 * max(dot(n, l), 0))` |
| `2` | Unlit | 顶点色 × tint（线框用的模式） |
| `3` | Normal | 世界法线当 RGB：`n * 0.5 + 0.5` |
| `4` | Depth | 线性视线距离 → 热力色带 |
| `5` | Uv | 棋盘 8 格/uv 单位 洋红 = uv 整数边界 |

模式编号是 `graphics::ShadeMode` 写进 `ScenePush::debug.x` 的 由 `scene3d.slang` 分支；
`Scene3D::shading` 是应用层唯一的入口（线框永远 Unlit）。

**为什么深度不用原始 z 缓冲**：透视下 z 在 `[0,1]` 上被近平面压得很不均匀
（本场景大多数片元都挤在 0.99 以上） 看不出东西。所以改用
`distance(worldPos, cameraPos)` 映射到 `[debug_depth_near, debug_depth_far]` 窗口，
示例里窗口自动以相机到注视点的距离为中心（`-` `=` 调半宽）→ 缩放时色带依旧铺满画面。

**uv 模式**用 `fwidth` 做抗锯齿：棋盘看拉伸 洋红粗线看接缝（球体的经线缝、
环面的环绕都一目了然）。盒子的 uv 是每面 0~1 所以每面正好一个方块。

```bash
./build/examples/shading
COSINE_EXIT_AFTER=2 ./build/examples/shading                      # 冒烟
COSINE_SHADE_MODE=normal COSINE_EXPORT_PNG=/tmp/n.png ./build/examples/shading
```

按键：拖拽轨道 / `Shift` + 拖拽平移 / 滚轮缩放 / `1`~`5` 切模式 / `W` 线框 /
`-` `=` 深度窗口半宽 / `G` 网格 / `H` HUD / `R` 重置。

---

## city — 等距体素小城（正交 ↔ 透视）

唯一一个用 **`Camera::orthographic`** 的示例。默认是标准等距角：方位 45°、
俯角 `atan(1/√2) ≈ 35.26°`（真等距投影的三轴角度）加正交投影；按 `P` 切透视，
视角不变但立刻出现近大远小。

城市是程序化生成的体素盒子（`city_build.hpp`）：

- 9×9 地块，每块 3×3 占地 + 1 单位街道 → 占地 35×35
- 楼高由“到市中心的距离”驱动：中心摩天楼、外围低层，再加一个随机高度
- 每栋楼只生成 4 面墙 + 屋顶 + **每层一圈窗带**（比墙面抬 0.03 避开深度打架）
- 全部合并成**一个网格** → 整座城一次 draw call
- 颜色随高度从暖色石材渐变到冷色玻璃

正交下有一个坑：网格的渐隐中心用的是 `GridPush::camera_pos`，而正交相机在
120 单位外 它当渐隐中心的话整片网格都会淡掉。所以正交时传 `target()`。

```bash
./build/examples/city
COSINE_EXIT_AFTER=2 ./build/examples/city                     # 冒烟
COSINE_EXPORT_PNG=/tmp/city.png ./build/examples/city        # 离屏导出
COSINE_CITY_PERSP=1 COSINE_EXPORT_PNG=/tmp/c.png ./build/examples/city  # 导出透视版
```

按键：拖拽轨道 / `Shift` + 拖拽平移 / 滚轮缩放 / `P` 正交↔透视 /
`N` 换一座城（换种子重建网格）/ `L` 太阳自转 / `G` 网格 / `H` HUD / `R` 重置。

---

## grid — 无限网格地面

编辑器式的地面网格。**地面不是几何体**，而是 `y = 0` 上的一个大四边形 + 程序化着色器：

- 片元里把世界坐标除以格距，用 `fwidth` 归一化 `abs(frac(c - 0.5) - 0.5)`，
  得到“每像素到最近格线的距离”—— 除以 `thickness` 后就是约 1 像素宽、自带抗锯齿的线
- 三级层次：次线 / 主线（每 10 格）/ 轴线（`x = 0` 与 `z = 0`，单独上色）
- 按到相机的水平距离平方衰减，远处平滑融进背景 → 视觉上无限延伸
- 覆盖率低于阈值的片元直接 `discard`，否则半透明片元也会写进深度

**绘制顺序**：网格先画并写深度 → 实体面后画。所以浮在网格上方的物体能正确遮挡它，
不会出现“网格透过物体”的穿帮。

四边形的半边长（2000）远大于渐隐距离（默认 90），所以看不到它的边；
相机远平面给到 700 避免网格被裁在远处。

```bash
./build/examples/grid
COSINE_EXIT_AFTER=2 ./build/examples/grid                    # 冒烟
COSINE_EXPORT_PNG=/tmp/grid.png ./build/examples/grid        # 离屏导出
```

按键：拖拽轨道 / `Shift` + 拖拽在地面上平移 / 滚轮缩放 / `[` `]` 调格距 /
`-` `=` 调渐隐距离 / `W` 线框 / `G` 网格开关 / `R` 重置 / `Esc` 退出。

---

## scene3d — 3D 管线能力展示

程序化生成的**体素浮岛 + 三件图元（球 / 环面 / 胶囊） + 地面网格线**，全部走 GPU 3D 管线。

它验证的是整条 3D 路径，而不只是“能画三角形”：

- **程序化几何**：`make_sphere` / `make_torus` / `make_capsule` / `make_voxel_terrain` / `make_grid_lines`。
  后端没有网格文件加载，形状全部是闭式公式。绕序统一为“从外侧看逆时针”。
- **体素地形**：高度图量化成整格，只生成暴露的顶面与侧面，**合并成一个 Mesh**，顶点色按高度插值，
  所以整个浮岛只要一次 draw call。
- **线框**：`make_edges` 按位置去重后收集唯一边，交给 line-list 管线（深度测试开 / 深度写关）。
  被面挡住的棱自动隐掉，不需要 CPU 侧算可见面。
- **投影标签**：`Camera::view_proj()` 把世界坐标投回屏幕像素，再用 `FontAtlas` 画 2D 文字。
  超过视锥边距或落在相机背后的标签直接跳过。
- **逐物体变换**：三个图元各自绕一个轴自转，模型矩阵在应用侧拼。
- **离屏**：`capture_scene3d(scene, overlay, w, h)` 的批顺序与窗口路径一致，导出的 PNG 可逐像素比对。

```bash
./build/examples/scene3d
COSINE_EXIT_AFTER=2 ./build/examples/scene3d                        # 冒烟
COSINE_EXPORT_PNG=/tmp/scene3d.png ./build/examples/scene3d        # 离屏导出
COSINE_SCENE3D_WIRE=1 COSINE_EXPORT_PNG=... ./build/examples/scene3d   # 强制线框
```

按键：左键拖拽轨道 / 滚轮缩放 / `W` 线框 / `G` 网格 / `L` 太阳自转 / `T` 标签 / `H` HUD / `Esc` 退出。

纯逻辑（几何生成 / 高度图 / 绕序）由 `test_example_scene3d` 锁住，不需要 GPU。

---

## node_editor — 节点编辑器（Blender 风格）

纯 2D 示例：一个**单控件**节点图画布（1 个 `Node` 子类）+ 一套纯数据的图模型。

```text
examples/node_editor/
├── graph.{hpp,cpp}    节点定义 / 端口 / 连线 / 求值（无 UI 无 GPU 可单测）
├── node_canvas.{hpp,cpp}  画布：世界 ↔ 视图换算 + 绘制 + 全部交互
├── menu.hpp           右键菜单项组装（画布只上报位置与命中）
└── main.cpp           初始图：渐变 + 颜色 → 混合（系数来自数值）→ 预览
```

- **数据与视图分离**：`Graph` 只有 `nodes` / `links` 两个数组；`node_layout()` 是绘制与命中共用的唯一几何来源。
- **类型化端口**：`Float` / `Color` 两种。`connect()` 校验端口存在、类型一致、禁止自连；一个输入口只保留一条线。
- **求值**：`evaluate_output()` 按 uv 递归求值（`Checker` / `Gradient` 直接读 uv），带记忆表；
  遇到环返回洋红而不是死循环。`Preview` 节点对 16×16 采样点求值画成预览板。
- **绘制**：连线是三次贝塞尔采样后按切线生成带状网格（不会在折点断裂）；
  网格线随缩放自适应格距；节点标题条 = 圆角矩形 + 底色盖掉下半段圆角。
- **视图变换**只有 `to_view()` / `to_world()` 两个函数，缩放时保持光标下的世界点不动。

交互：左键拖节点（`Shift` 点选） / 拖插口拉线 / **从已连线的输入口拖出 = 摘下来改接** /
左键拖空白框选 / 中键平移 / 滚轮以光标为锚点缩放 / 右键加节点（命中节点时先给删除项）/
`Delete` 删除选中 / `F`、`Home` 框全 / `Ctrl+A` 全选。

```bash
./build/examples/node_editor
COSINE_EXIT_AFTER=2 ./build/examples/node_editor                        # 冒烟
COSINE_EXPORT_PNG=/tmp/nodes.png ./build/examples/node_editor          # 离屏导出
```

图模型 + 画布交互（拖节点 / 连线 / 改接 / 框选 / 缩放锚点 / 删节点 / 右键上报）由 `test_example_node_editor` 锁住，不需要 GPU。

---

## noise — 程序化噪声展示台

GPU 噪声：`Scene3D::noises`（`NoisePush` + `noise.slang`）在 3D 阶段画一块屏幕矩形，
`NoiseCanvas` 只吃交互并上报 bounds。

```text
examples/noise/
├── noise_params.hpp    NoiseParams -> NoisePush（钳制 / 取整，无 GPU 可单测）
├── noise_presets.hpp   4 套预设：云 / 地形 / 细胞 / 大理石
├── noise_canvas.hpp    画布控件：拖平移 / 滚轮缩放（光标锚点）/ 双击复位
└── main.cpp            参数面板（Slider / Dropdown / Checkbox / Button）+ 快捷键
```

- 噪声：Value / Perlin / Simplex / Worley F1 / Worley F2−F1 / White。
- 合成：Single / fBm / Turbulence / Ridged；八度 1..8。
- 显示：Gray / Heat / Contour（fwidth 等高线）/ Relief（屏幕空间高度场法线 + 光照）/ RGB。
- 可平铺：scale 取整 + 每层整数周期；动画 = 时间平移；总览 = 3×2 六种并排。

按键：`1..6` 切类型 / `Space` 动画 / `Tab` 切合成 / `D` 切显示 / `N` 随机种子 /
`R` 重置 / `G` 总览 / `Esc` 退出。

```bash
./build/examples/noise
COSINE_EXIT_AFTER=2 ./build/examples/noise                              # 冒烟
COSINE_EXPORT_PNG=/tmp/noise.png ./build/examples/noise                 # 离屏导出
COSINE_NOISE_PRESET=1 COSINE_EXPORT_PNG=/tmp/terrain.png ./build/examples/noise
```

GPU 契约（6 种噪声互异 / 参数生效 / 平铺周期 / 5 种显示）由 `test_graphics_noise` 锁住；
参数钳制与预设由 `test_example_noise` 锁住。

---

## normals — 法线实验室

法线可视化：法线矩阵用逆转置（`ScenePush::shading.y=1` 退回 naive mat3 做对比），
法线贴图走 `MeshDraw::normal_texture` + `Scene3D::normal_map_strength`。

```text
examples/normals/
├── normal_map.hpp       CPU 可平铺程序化法线贴图（RGBA8 UNORM，解析求导）
├── normal_geometry.hpp  硬边副本 / 法线线段 / 面法线线段 / +Z 贴图面板
├── normals_scene.hpp/.cpp  Drawable：相机 / HUD / 4 种模式与配置
└── main.cpp             场景摆放 + 右侧参数面板（Splitter + Panel）
```

模式：`1` 法线着色（世界法线 RGB，平滑 vs 硬边并排）/ `2` 法线向量（顶点法线线段，
硬边球显示面法线）/ `3` 非均匀缩放（拉长网格对比逆转置与 naive mat3）/ `4` 法线贴图
（程序化贴图 + 导数 TBN，不需要切线顶点属性）。

按键：`1..4` 切模式 / `W` 线框 / `M` 法线贴图 / `X` 错误法线矩阵 / `H` HUD / `R` 重置 / `Esc` 退出。

```bash
./build/examples/normals
COSINE_EXIT_AFTER=2 ./build/examples/normals                            # 冒烟
COSINE_NORMALS_MODE=2 COSINE_EXPORT_PNG=/tmp/scale.png ./build/examples/normals
COSINE_NORMALS_MODE=3 COSINE_NORMALS_NO_MAP=1 COSINE_EXPORT_PNG=/tmp/nomap.png ./build/examples/normals
```

GPU 契约（逆转置 vs naive mat3 亮度差 / 法线贴图开关与强度 / Normal 调试着色不扰动）
由 `test_graphics_normals` 锁住；CPU 几何与贴图生成由 `test_example_normals` 锁住。

---

## lighting — 光照实验室

单方向光 + 6 种光照模型同屏对比：`Scene3D::light_model` / `light_ambient` /
`light_intensity` / `specular_strength` / `shininess` + `light_direction`。

```text
examples/lighting/
├── lighting_config.hpp   LightingConfig / 方向换算（azimuth/elevation → 单位向量）
├── lighting_presets.hpp  6 套预设：默认日光 / 柔光 / 强高光 / 经典高光 / 卡通 / 逆光
├── lighting_scene.hpp/.cpp  Drawable：相机 / HUD / 场景搭建
└── main.cpp            场景模型 + 右侧参数面板（Slider / Dropdown / Checkbox）
```

模型：`1` Lambert / `2` Half-Lambert / `3` Phong / `4` Blinn-Phong / `5` Toon 3 阶 /
`6` Flat（屏幕导数面法线硬边）。参数：光源方位/高度、环境光、漫反射强度、
高光强度、高光指数；DropDown 选预设。

按键：`1..6` 切模型 / `W` 线框 / `G` 网格 / `H` HUD / `Tab` 下一个预设 / `R` 重置 / `Esc` 退出。

```bash
./build/examples/lighting
COSINE_EXIT_AFTER=2 ./build/examples/lighting                            # 冒烟
COSINE_LIGHTING_MODEL=4 COSINE_EXPORT_PNG=/tmp/toon.png ./build/examples/lighting
COSINE_LIGHTING_PRESET=2 COSINE_EXPORT_PNG=/tmp/spec.png ./build/examples/lighting
```

GPU 契约（6 种模型互异 / 环境光与强度 / 高光强度与指数）由 `test_graphics_lighting` 锁住；
方向换算与预设由 `test_example_lighting` 锁住。

---

## pixel_light_studio — 星露谷风格 2D 物理光照与像素编辑工作台

2.5D 高度场光照：太阳阴影、环境光遮蔽、水面高光、地面薄雾、体积光柱、
局部灯火、草地摆动、夜间萤火。太阳阴影改为 CPU 烘焙：高度场挤影 + 竖直 sprite 投影拉伸 +
确定性模糊，无逐像素随机噪点 运行时 shader 只采样世界空间阴影纹理。
程序内已融合为单一可编辑世界场景：测试底板与正式地图共用同一套分层网格/资源/法线/阴影管线。
`导入正式地图` 从 `pixel_light_map.txt` 载入正式地图六层格子；`测试底板` 回到 960×720 测试布局。
`编辑模式` 支持选择/放置/删除地块 选中后可调高度/遮罩并应用或删除。
选择工具下拖拽选中地块可移动到新格；`撤销 Z` `重做 Y`（最多 128 步 / 16 个大快照）；
`保存世界` / `读取世界` 写入 `build/pixel_light_studio/stardew/pixel_light_edited_world.txt` 含图层/覆盖属性/灯火。
放置/删除/移动/改属性只重烘受影响矩形区域的底板/法线/阴影投影列表 正式地图编辑不再整图重烘。

素材不提交进仓库：先用 xnbcli 解包到 `build/pixel_light_studio/stardew/unpacked/` 再用工具烘焙。
测试场还需要解包 `Buildings/houses` `TerrainFeatures/tree1_spring` `TerrainFeatures/grass`
`TileSheets/Craftables` 到同一目录。

```bash
./build/tools/stardew_import build/pixel_light_studio/stardew/unpacked build/pixel_light_studio/stardew
./build/examples/pixel_light_studio
COSINE_PIXEL_LIGHT_PRESET=dusk COSINE_EXPORT_PNG=shot.png ./build/examples/pixel_light_studio
COSINE_PIXEL_LIGHT_EXAMPLE=1 COSINE_EXPORT_PNG=shot.png ./build/examples/pixel_light_studio
```

烘焙产物在 `build/pixel_light_studio/stardew/`：
- 正式地图：`pixel_light_world_albedo.png` / `pixel_light_world_masks.png`（R=高度 G=遮挡 B=水面 A=植被）/ `pixel_light_lights.txt`
- 原始材质图：直接读取 `unpacked/<原始文件名>`（不切图 不重新打包）
- 每张原始材质图的默认遮罩/法线：`pixel_light_sheets/<prefix>_masks.png` / `_normals.png`（与原始图尺寸和坐标完全一致）
- 资源元数据：`pixel_light_resources.txt`（记录材质图列表与资源原始矩形；手动框选资源保存到 `pixel_light_custom_resources.txt`）
- 正式地图可编辑网格：`pixel_light_map.txt`（图层/每格资源索引 供编辑器导入）
- 正式地图法线：`pixel_light_world_normals.png`

正式地图按键：`1..4` 昼夜预设 / `Tab` 下一个预设 / `D` 显示模式 / `F` 薄雾 / `S` 阴影 /
`G` 切场景 / `H` HUD / `R` 重置 / 鼠标拖拽平移 滚轮缩放 / 方向键平移 / `Esc` 退出。
两个场景面板都有 `锁帧 60` 开关。

元素测试场（左侧面板 + 底部资源交互栏 + 可编辑底板）：

- 放置默认使用资源逐像素遮罩；混合水岸 tile 的陆地像素不标水面；勾选 `覆盖默认遮罩`
  后才用面板上的高度/遮挡/水面/植被覆盖
- 水面像素 `masks.r` 存水深 阴影烘焙按负高度生成水池内阴影 岸线不向地面外侧投影
- `元素默认属性` 可改选中资源的默认高度 遮挡 植被 法线强度 保存到 `pixel_light_resource_overrides.txt`
  重跑导入工具不会覆盖该文件
- `法线画笔` 启用后左键按角度/倾斜/半径画法线 右键重置为平面法线 太阳光与局部灯火都使用法线
- 资源像素编辑：纹理参考画布直接显示选中的原始材质图区域；`保存图集` 写入
  `pixel_light_sheets/<prefix>_masks_override.png` 与 `<prefix>_normals_override.png`（与原始材质图尺寸一致）
  重跑导入工具后仍优先加载；`重置像素` 恢复对应材质图默认值
- 水面的动态波纹叠加在基础法线之上

- 资源交互栏改为原始材质图画布：顶部下拉选择材质图 左键拖动画矩形框选资源 中键平移 滚轮缩放
- 支持 `吸附 16px 网格` 开关（默认开启） 关闭后按整数像素自由框选
- 框选结果同步地图选中与资源像素编辑；地图点击地块会反向同步材质图和矩形框
- 放置类型：资源 / 灯火 / 橡皮（灯火工具和橡皮不再占用资源栏）
- 左键贴当前资源 右键擦除 中键拖动画布 滚轮缩放 方向键平移
- 底板可选单色或棋盘网格 底色 R/G/B 棋盘色 R/G/B 格子大小均可调
- 放置属性：高度 遮挡 水面 植被 可改 选资源时自动填入默认值
- 灯火工具：点一下放一盏灯 可调半径 强度 色温
- 预设按钮：`示例布局` `清空地块` `清空灯火` `重置视角`
- 按键：`1..4` 昼夜 / `Tab` 预设 / `D` 显示 / `F` 薄雾 / `S` 阴影 / `G` 切场景 / `H` HUD / `R` 重置视角

环境变量：`COSINE_STARDEW_DIR`（默认找 `build/pixel_light_studio/stardew`）、`COSINE_PIXEL_LIGHT_PRESET=dawn|noon|dusk|night`、`COSINE_PIXEL_LIGHT_DISPLAY=0..5`、`COSINE_PIXEL_LIGHT_TIME=秒`、`COSINE_PIXEL_LIGHT_EXAMPLE=1`、`COSINE_PIXEL_LIGHT_IMPORT_MAP=1`、`COSINE_EXPORT_PNG`、`COSINE_EXPORT_DELAY`、`COSINE_EXIT_AFTER`。

资源 override 契约：默认烘焙文件为 `pixel_light_sheets/<prefix>_masks.png` / `_normals.png`；手动修改写入 `*_masks_override.png` / `*_normals_override.png`、`pixel_light_resource_overrides.txt`、`pixel_light_custom_resources.txt`。重跑 `stardew_import` 只覆盖默认烘焙产物，不覆盖这些手动文件；读取时逐像素 override 优先于标量 override 与默认烘焙。

显示模式：`0` 最终画面 `1` Albedo `2` 高度遮罩水面 `3` 太阳阴影 `4` 薄雾 `5` 局部灯火。

---

## interaction_demo — 帧号脚本输入 + 录制/重放 + 音频混流

UI 示例支持按帧号注入 hover / click / key / drag 输入脚本；默认播放内置脚本 演示按钮、滑块、文本框与复选框交互。

```bash
# 实时预览内置脚本
./build/examples/interaction_demo

# 录制真实窗口输入（退出时保存脚本）
COSINE_RECORD_INPUT=build/input.iin ./build/examples/interaction_demo

# 离线重放脚本并导出带音频的视频
COSINE_INPUT_SCRIPT=build/input.iin \
  COSINE_EXPORT_VIDEO=build/interaction.mp4 COSINE_EXPORT_AUDIO=1 \
  ./build/examples/interaction_demo

# 单帧导出
COSINE_EXPORT_PNG=build/interaction.png ./build/examples/interaction_demo
```

导出环境变量：`COSINE_EXPORT_VIDEO`、`COSINE_EXPORT_WIDTH/HEIGHT`、`COSINE_EXPORT_FPS`、`COSINE_EXPORT_FRAMES/SECONDS`、`COSINE_EXPORT_AUDIO`（路径或 `1`）、`COSINE_EXPORT_AUDIO_RATE`（默认 `48000`）、`COSINE_EXPORT_AUDIO_CHANNELS`（`1|2` 默认 `2`）、`COSINE_EXPORT_AUDIO_FORMAT`（`wav|pcm`）、`COSINE_EXPORT_AUDIO_BITRATE`（默认 `128k`）。编码后端/硬件/色彩/元数据/续渲等阶段 4 环境变量见 `docs/export.md`。

边界：离线音视频导出使用 `Application::export_video()` 的离屏捕获 + `FrameSink` + `AudioTimeline`，音频只由帧号和采样率计算，不使用实时音频设备时钟；实时系统窗口抓取只在 `pixel_lens` 等独立工具中使用，不进入核心渲染图。

---

## primitive_demo — 图元展示台

左侧操作面板可调 `ui_scale`（0.25~4.0 拖动预览 点“应用”提交）、线宽、最小物理宽度、缩放策略（量化/连续/固定物理）与“吸附物理像素”；主区域显示物理像素整数网格、网格吸附单格选框与两种页面：
- `总览`：对比三种图元策略
- `图元`：矩形、边框、圆角矩形、正交线、斜线、折线、圆/环、Cap/Join
- 示例模式：`Crisp` / `Smooth` / `Crisp+Fixed` / `全部对比`
- `R` 恢复 `ui_scale=1.0`

```bash
./build/examples/primitive_demo
COSINE_UI_SCALE=2 COSINE_EXPORT_PNG=shot.png ./build/examples/primitive_demo
```

---

## 构建与冒烟速查

```bash
# 全部示例
cmake --build build -j

# 逐个冒烟（正常退出 + 校验错误计数）
for ex in ui_demo graphics_demo font_lab cube grid city shading scene3d node_editor noise normals lighting moss multi_window pixel_light_studio primitive_demo; do
  (cd build/examples && COSINE_EXIT_AFTER=2 ./$ex 2>&1 \
     | grep -Ei 'VUID-|validation (error|warning)' && echo "$ex: 有校验问题" || echo "$ex: ok")
done

# 高 DPI 下检查字形清晰度与命中位置
COSINE_UI_SCALE=2 COSINE_EXIT_AFTER=3 ./build/examples/font_lab

# 离屏导出（不需要窗口内容正确也能看出布局问题）
COSINE_EXPORT_PNG=/tmp/shot.png ./build/examples/font_lab
```

---

## native_window — 原生 Win32 窗口 + 亚克力自定义标题栏

仅 Windows 构建 不引用或修改 `src` 任何代码 直接调用 Win32 / DWM / GDI 原生 API：

- 无系统标题栏窗口 自定义标题栏高度 44px 并按 DPI 缩放
- 标题栏按钮由 GDI 自绘并响应鼠标：菜单 最小化 最大化/还原 关闭
- `WM_NCHITTEST` 返回 `HTCAPTION` 拖动 双击最大化 边缘缩放
- 标题栏区域不绘制背景 透出 DWM 系统 backdrop
- Win11 使用 `DWMWA_SYSTEMBACKDROP_TYPE = DWMSBT_TRANSIENTWINDOW`
- Win10 回退到 `SetWindowCompositionAttribute` 的 `ACCENT_ENABLE_ACRYLICBLURBEHIND`
- 主体内容区域由 GDI 绘制并显示当前 Acrylic 是否启用
- `COSINE_EXIT_AFTER=秒` 可用于自动退出的冒烟

```bash
./build/examples/native_window
```

---

## window_control — 外部窗口置顶与描边颜色控制

仅 Windows 构建 不引用也不修改 `src` 不注入目标进程：

- 点击“选择窗口”后左键点选任意顶层窗口 低层鼠标钩子只用于选择并吞掉该次点击
- “始终置顶”通过 `SetWindowPos` 设置 `HWND_TOPMOST` 并定时监控 被重置时自动恢复
- “启用描边颜色”通过 Win11 DWM `DWMWA_BORDER_COLOR` 修改边框颜色
- “描边颜色”按钮打开系统颜色选择对话框
- 目标切到前台时重新应用置顶与描边 避免被其他窗口覆盖或重置
- 切换目标、清除、恢复或退出时恢复目标窗口原始置顶状态与边框颜色（未知原始边框色时恢复 DWM 默认值）
- 支持 560x350 逻辑尺寸布局按 DPI 缩放
- `COSINE_EXIT_AFTER=秒` 可用于自动退出的冒烟

```bash
./build/examples/window_control
COSINE_EXIT_AFTER=3 ./build/examples/window_control
```

描边颜色需要 Windows 11 的 DWM 属性；对忽略 DWM 框架颜色的自绘标题栏窗口可能无效。

---

## inject_arcade — 注入 DLL 把记事本变成文字游戏机

仅 Windows 构建 独立示例 不引用也不修改 `src`：

- `inject_arcade.exe`：启动或附加记事本进程 通过 `CreateRemoteThread + LoadLibraryW` 注入同目录 `inject_arcade_payload.dll`
- `inject_arcade_payload.dll`：在记事本进程内找到 `RichEditD2DPT` 子窗口 用 `WM_GETTEXT` / `WM_SETTEXT` 读写文档内容 用 `WH_KEYBOARD_LL` 接管游戏按键
- 不画透明覆盖层 直接把文档内容替换成 ASCII 游戏画面
- 进入游戏前保存原始文本和原 RichEdit 字符格式 用 `EM_SETCHARFORMAT` 动态切换为 `Consolas` 等宽字体 退出或卸载时恢复原文和原字体
- 默认启动新的空白记事本 支持 `--pid` 附加已有记事本

模式（游戏内按键 `Arrow/WASD` 移动 `P` 暂停 `R` 重开 `Esc` 退出并恢复原文）：

| 热键 | 功能 |
|---|---|
| `Ctrl+Alt+1` | 贪吃蛇 |
| `Ctrl+Alt+2` | 2048 |
| `Ctrl+Alt+P` | 暂停 / 继续 |
| `Ctrl+Alt+R` | 重新开始（若热键被占用会回退 Ctrl+Alt+Shift+R） |
| `Ctrl+Alt+0` | 停止游戏并恢复原文档与字体 |
| `Ctrl+Alt+Q` | 恢复并卸载 payload DLL |

```bash
./build/examples/inject_arcade --game snake
./build/examples/inject_arcade --game 2048
./build/examples/inject_arcade --pid 12345 --game snake
./build/examples/inject_arcade --inspect
./build/examples/inject_arcade --eject
COSINE_EXIT_AFTER=4 ./build/examples/inject_arcade --game snake
```

`--inspect` 打印记事本窗口和内部子窗口；`--eject` 通知 payload 恢复文本和字体后卸载。`COSINE_EXIT_AFTER=秒` 用于冒烟：到时恢复文档退出并关闭注入器启动的记事本。

游戏只对前台记事本接管按键 不记录按键内容 不联网；Ctrl/Alt/Win 组合键会放行 以免影响全局热键和系统快捷键。

---

## inject_lab — DLL 注入记事本实验

仅 Windows 构建 独立示例 不引用也不修改 `src`：

- `inject_lab.exe`：启动或附加记事本进程 通过 `CreateRemoteThread + LoadLibraryW` 注入同目录 `inject_payload.dll`
- `inject_payload.dll`：在记事本进程内直接操作目标窗口 只依赖 Win32 / DWM / GDI
- 默认启动一个新的 `notepad.exe`，也支持 `--pid` 附加已有记事本
- Win11 打包版记事本路径会显示为 `WindowsApps\Microsoft.WindowsNotepad...\Notepad\Notepad.exe`
- 不使用整窗透明覆盖层 直接操作记事本 HWND 性能开销小

窗口整蛊模式（热键 `Ctrl+Alt+1..4` 切换 `Ctrl+Alt+0` 恢复关闭，`Ctrl+Alt+Q` 卸载 DLL）：

| 模式 | 内容 |
|---|---|
| `dodge` / `1` | 鼠标靠近标题栏时窗口向远离鼠标方向躲避 安全后缓慢回到原位 |
| `quake` / `2` | 进入模式、回车或 `Ctrl+S` 时窗口短暂震动 |
| `jelly` / `3` | 用 `SetWindowRgn` 生成波浪形窗口边界 约 20fps 变化 |
| `rainbow` / `4` | 用 DWM 属性循环标题栏 边框和文字颜色 约 20fps |
| `off` / `0` | 停止效果并恢复窗口位置 区域和 DWM 颜色 |

`dodge`、`quake` 只移动非最大化/非最小化窗口并在关闭或卸载时恢复位置；`jelly` 会先保存原始窗口区域并在关闭或卸载时恢复；`rainbow` 在关闭或卸载时把 DWM 颜色恢复默认值。

```bash
./build/examples/inject_lab --mode dodge
./build/examples/inject_lab --pid 12345 --mode quake
./build/examples/inject_lab --mode jelly
./build/examples/inject_lab --mode rainbow
./build/examples/inject_lab --inspect
./build/examples/inject_lab --eject
COSINE_EXIT_AFTER=4 ./build/examples/inject_lab --mode dodge
```

`--eject` 会通过命名共享内存通知 payload 恢复窗口并调用 `FreeLibraryAndExitThread` 卸载。`--inspect` 只枚举记事本进程和窗口不注入。注入目标默认限制为记事本进程，`--allow-any` 可关闭该限制。`COSINE_EXIT_AFTER=秒` 用于冒烟：到时卸载 payload 并关闭由注入器启动的记事本。

`dodge` 和 `quake` 的移动帧率默认 60 可用 `COSINE_INJECT_FPS=15..144` 调整；`jelly` 和 `rainbow` 的窗口属性更新固定在约 20fps 以降低重绘开销。

仅用于本机实验：不要注入安全进程、游戏反作弊或他人的进程。

---

## code_editor — 直角主题代码编辑器

单文件/多页签编辑器：行号、当前行/选区、语法高亮、撤销重做、剪贴板、文件读写、搜索替换、IME preedit/commit。

```bash
./build/examples/code_editor
COSINE_EDITOR_SELFTEST=1 ./build/examples/code_editor
COSINE_EDITOR_AUTOTEST=1 ./build/examples/code_editor
COSINE_EXPORT_PNG=code_editor.png ./build/examples/code_editor
```

- 页签栏：`+` / Ctrl+N 新建，点击切换，`x` / Ctrl+W 关闭，Ctrl+Tab 切换
- 搜索替换：Ctrl+F 查找（Enter 下一个 Shift+Enter 上一个），Ctrl+H 替换（Tab 切换 Find/Replace 字段，Enter 替换当前 Ctrl+Enter 全部替换，Esc 关闭）
- IME：聚焦后自动开启平台 IME preedit 候选窗，commit 写入当前页签或搜索字段
- `COSINE_EDITOR_AUTOTEST=1` 在真实窗口事件循环中自动完成点击、按键、IME、搜索替换、多页签验证
- 自测不创建窗口；所有入口都遵循 `cosine_app` 冒烟规范

---

## markdown_viewer — 直角主题 Markdown 阅读器

解析并渲染 ATX 标题、段落、粗斜体/行内代码/链接/删除线、列表/任务列表、引用、代码块、分割线、GFM 表格、图片，以及基础 HTML 标签。

```bash
./build/examples/markdown_viewer
COSINE_MARKDOWN_FILE=docs/todo.md ./build/examples/markdown_viewer
COSINE_MARKDOWN_SELFTEST=1 ./build/examples/markdown_viewer
COSINE_MARKDOWN_SCROLL=300 COSINE_EXPORT_PNG=markdown.png ./build/examples/markdown_viewer
```

- 表格：`|` 表头 + `:---`/`---:`/`:---:` 分隔行，等宽列与网格线渲染
- 任务列表：`- [ ]` / `- [x]`，绘制方框与选中填充
- 图片：`![alt](path)` 与 `<img src alt>`，相对路径按 Markdown 文件目录解析并缓存上传纹理，失败显示 alt 占位框；内建 sample 引用的 `assets/fonts/default8.png` 会走资源搜索路径
- HTML：支持 `b/strong`、`i/em`、`code/kbd/tt`、`s/strike/del`、`a href`、`span`、`br`、`img`、`hr` 与常见实体；未知/块级标签剥离后保留内部文本
- 自测覆盖解析、HTML/图片、布局响应、表格/任务/图片 op 计数

---

## dep_graph — 仓库级依赖图与 unused include 分析

GUI 示例：扫描整个仓库的 C/C++ 依赖关系，绘制目录聚合/文件级依赖图，并用 clang-tidy `misc-include-cleaner` 分析未直接使用的 include。

```bash
./build/examples/dep_graph
COSINE_EXPORT_PNG=dep_graph.png ./build/examples/dep_graph
COSINE_DEP_GRAPH_AUTOTEST=1 ./build/examples/dep_graph
COSINE_DEP_GRAPH_SELFTEST=1 ./build/examples/dep_graph
COSINE_DEP_GRAPH_SELFTEST=1 COSINE_DEP_GRAPH_SELFTEST_SEMANTIC=1 ./build/examples/dep_graph
COSINE_EXIT_AFTER=3 ./build/examples/dep_graph
```

- 界面：顶部 Analyze / Cancel / Run unused / Unused: Selected / Fit / Search；左侧多行排除/添加输入框、Layout 复选框（File view / Dependency layers / Layer view / Focus view）、Focus selected / Fit visible / Reset layout 按钮、View options 复选框（All edges / Aggregate edges / Curved edges / Arrows / Labels / Dim unrelated）、build 目录、clang-tidy 路径与统计摘要；中央依赖图画布；右侧虚拟化文本报告
- 默认排除 `build*`、`cmake-build-*`、`out`、`dist`、`_deps`、`third_party`、`third-party`、`external`、`vendor`、`subprojects`、`.git`、`.zed`、`.cache`、`.vs`、`node_modules`、`assets`、`docs`、`scripts`、`interpreter`、`tools`、`examples`；左侧多行输入框可任意增删，规则按顺序求值（后命中生效）：普通行=排除，`!pattern`=添加/反排除（如 `!src/backend`）；父目录被排除但存在 `!` 子规则时会继续向下遍历，Reset default excludes 恢复默认
- 默认扫描整个仓库；排除规则只决定不进入图节点，include 解析仍会把 `_deps` 等识别为 external；外部节点不进入项目图
- 启动默认只跑结构分析，不自动运行 clang-tidy；`Run unused` 分析全部源文件，`Unused: Selected` 只分析选中 .cpp；Cancel 会终止当前 clang-tidy 子进程，语义分析默认 2 个 worker（`COSINE_DEP_GRAPH_JOBS=1..4`）
- 语义 unused 结果按源文件 + 其传递头文件签名缓存，重复运行与仅改无关文件时复用缓存；自动检测 PATH / `LOCALAPPDATA/Zed` / LLVM 下的 `clang-tidy`，也可左侧手动填写路径
- 图视图：默认目录聚合；双击目录块进入文件级；文件级默认只画选中/悬停相关边和邻域高亮，`All edges` 显式显示全图边；搜索只淡化节点不截断边，跨区域边可见；`Arrows` / `Labels` / `Dim unrelated` 控制箭头、标签和邻域淡化；悬停 tooltip、箭头方向、`F` Fit、`Esc` 清空选择
- 边绘制：目录/层聚合边用弧线，文件级跨 cluster 边经 cluster 边界锚点做 hierarchical bundling 曲线；普通边低透明度分组批绘，相关/悬停边高亮并带方向箭头，选中边最前加粗；`Aggregate edges` 把同节点对的多条边合并并显示 `xN` 数量标签（关闭可看单条 include 详情）；`Curved edges` 默认关闭（默认直线），可即时切换曲线与边界直线
- Focus 邻域视图：选中节点居中，outgoing 在右、incoming 在左、2-hop 传递依赖在外围，无关节点隐藏；超过 64 个节点时折叠为 `其余 N 个` 聚合节点；点击边高亮并显示 include 行/flags，边详情中的 from/to 可点击跳转文件；支持悬停边预览
- Layer 视图：按 core / graphics / model / events / ui / platform / backend / cosine / export / test 等目录层排列；卡片尺寸随文件数变化，显示文件数、in/out、unused、cycle；同层初始按 in/out 数量排序后做三轮邻层 barycenter 排序，超过最大带宽自动换行
- 布局排列优化：Cluster / File 视图目录按层顺序排序；File 目录内文件按 degree 降序 + 路径排序，节点在网格列内居中；Focus 视图 direct 列按 cluster/degree 排序、2-hop 按父节点 barycenter 排序、mixed 按 cluster 分组并带 `2-hop in / incoming / selected / outgoing / 2-hop out` 列标题；文件节点拖动限制在所属 cluster 框内；跨 cluster 曲线边界锚点跟随实际源/目标节点位置分布
- Dependency layers 文件级依赖分层：SCC 凝聚后按依赖最长路径分列（被依赖在左、依赖方在右），循环 SCC 同层且同列环边用弧线区分；每列多轮邻层 barycenter 排序，列背景带显示 `layer N`；节点尺寸按 degree 分级，并与 File view 一样支持边过滤、聚合边、曲线/直线、箭头、LOD、拖拽 pin、搜索、边详情和 minimap
- 文件级视图：双击目录标题折叠 cluster、双击折叠卡片展开；面包屑显示 `All / src / ... / file`，点击路径段或按 Backspace 返回上一级；点击 `All` 回到目录聚合视图
- 交互补全：`Ctrl+F` 聚焦搜索框，`Enter` / `Shift+Enter` 循环下一个/上一个匹配并自动居中，`Esc` 清空搜索或选择；`F` Fit、`Backspace` 返回上一级；右下角 minimap 显示视口总览框，可点击/拖拽平移；节点可拖动并 pin 在当前位置，`Reset layout` 清除全部 pin
- 命中优先级：面包屑 > minimap > 节点（拖动/选择）> 边（选择详情）> 背景拖拽平移；双击目录标题折叠/展开，双击普通节点聚焦
- 视觉编码与 LOD：文件节点宽度/边框厚度按 in+out 分级（节点宽度随 degree 增长，边框 1.0–1.9px）；cycle 节点有红色环，unused 节点右上角显示数量徽标；底部统一图例（header/source/cluster/cycle/unused）；缩小到阈值以下隐藏标签/箭头/徽标/边计数（只留色块与边），放大后显示文件名与完整边细节；节点/边路径/文字均按视口裁剪，布局只在结构变化、布局切换、折叠、聚合切换或 Focus 中心变化时重建
- 大图性能与降级：仓库实测约 400 文件 / 1370 项目边；`test_dep_graph` 增加 GraphCanvas 布局/搜索跳转/边命中/边详情/拖动 pin 与 420 节点 1200 边合成压力用例；可见边 > 2000 时简化曲线采样并关闭箭头/边计数，> 3500 曲线降为 2 段，> 5000 只保留高亮/悬停/选中边（底部显示 `dense: LOD/simplified`）
- 图分析：层级/目录边、include 方向、条件编译边、unresolved、循环依赖、orphan headers、fan-in/out、传递冗余候选、传递影响
- 命令行环境变量：`COSINE_DEP_GRAPH_ROOT=路径` 指定扫描根目录；`COSINE_DEP_GRAPH_JOBS=1..4` 语义分析并发数；`COSINE_DEP_GRAPH_SELFTEST=1` 无窗口自测结构分析与默认排除；追加 `COSINE_DEP_GRAPH_SELFTEST_SEMANTIC=1` 同时验证 clang-tidy 语义 unused 解析；`COSINE_DEP_GRAPH_AUTOTEST=1` 自动跑选中文件语义 unused 并验证二次缓存命中
