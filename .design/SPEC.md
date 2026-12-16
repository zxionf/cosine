# Spec

> 当前设计事实：只写现状。历史见 git 与 `docs/review/`。

## 项目定位

- 近期：通用 2D GUI 框架（自研 retained-mode UI，Vulkan，Linux Wayland + Windows）。
- 中期：脚本驱动动画（XEL）、时间轴关键帧编辑器、2D 动画导出（离屏 + 视频编码）；独立 3D 管线（深度缓冲 + 深度测试，与 2D UI 管线并行）。
- 长期：2.5D / 3D 场景编辑。
- 非目标：3D 骨骼动画、物理、音频/视频解码、插件系统、多人协作、完整 IDE、即时模式 GUI。

## 技术栈

- C++20；CMake（>= 4.0）；backend 收敛为静态库。
- Vulkan（vulkan-hpp RAII），仅 Vulkan 后端，当前渲染 2D。
- GLFW：Linux Wayland + Windows，X11 为可选项。只在桌面层（`cosine_platform_glfw` /`cosine_app`）。
  `cosine_backend` 可无窗口使用（安卓移植见 `docs/platform_port.md`）。
- GLM、STB（固定 commit）、FreeType。
- Shader：Slang 为主，glslc 回退。
- UI：自研控件树（`Node` 单类），不引入第三方 UI 库。
- 脚本：XEL 解释器（token/lexer/parser/AST/evaluator/environment）。

## 约束

- Vulkan-only；2D UI 与 3D 两条管线并行，接口不写死 2D 假设。
- Linux Wayland 与 Windows 一级目标；资源统一 `assets/`，按 `COSINE_ASSET_DIR` → 可执行文件旁 → 构建期注入定位；
  可注入 `backend::set_asset_reader` 换成非文件系统来源（安卓 APK assets）；
  `shaders/*.spv` 与 `fonts/default8.png` 编译期嵌进 `cosine_backend`（`read_asset` 的兜底）。
- 依赖保持最小集；新增依赖先记决策。
- 视频导出走外部编码器（ffmpeg）管道。
- Debug 构建必须过 Vulkan validation；资源/初始化失败给出明确错误。

## 分层与目录

```
src/backend/    vulkan_context、surface、swap_chain、frame_loop、
                renderer、vulkan_resources、font_atlas_owner、render_backend、png_writer、vertex_layout
                设备级：vulkan_context / vulkan_resources / font_atlas_owner；
                每窗口：surface / swap_chain / frame_loop / renderer（支持多窗口）
                不依赖 GLFW：实例扩展由平台注入，Surface 只收平台建的 handle + WindowState
src/platform/   asset_path（资源定位 / 可注入 AssetReader）、png_writer、window（GLFW：EventSource + WindowState）
src/graphics/   DrawList/DrawBatch/Vertex（零 GPU 依赖）、图元、FontAtlas、SdfAtlas、FrameStats、DisplayScale
src/ui/         Node 控件树、布局、事件、焦点、控件、主题、UISystem、UiRuntime（不依赖 model/backend）
src/model/      scene/property/timeline/easing/player、Command/CommandStack、serialize
src/cosine/     编辑器：app（组合根/外壳/项目动作）、document（文档+撤销+选中）、
                panels（场景树/属性/时间轴/预览）、views（SceneView/TimelineView）、util
src/events/     InputEvent、KeyCode/Modifier
interpreter/    XEL 解释器（与 UI 解耦，可嵌入）
examples/       ui_demo / graphics_demo / font_lab / multi_window / moss
                （UI 示例是「建树 + app.run()」，graphics_demo 不走 UI，
                 multi_window 验证一个 device 驱动 N 个窗口）
test/           CTest
assets/         shader、字体、sdf/（MTSDF 图标图集，由 tools/mtsdf_gen 烘焙）
tools/          mtsdf_gen（开发期工具，不参与运行时；依赖 msdfgen，走 FetchContent）
```

依赖单向：`graphics` 不依赖 backend；`ui` 依赖 `graphics` + `events`；`backend` 消费 `graphics` 的 DrawList。

## 抗锯齿（SDF）

所有圆角与图标都走**解析/图集距离场**，而不是几何细分或 MSAA：

- `graphics/sdf.hpp`：圆角矩形、圆角环、MTSDF 图标，每个图元 **1 个 quad**；
- `src/shaders/ui.slang`：按顶点 `kind`（0 精灵 / 1 矩形 / 2 环 / 3 图集）分支，
  覆盖率 = `saturate(0.5 - d / fwidth(d))`，同时乘 rgb 与 alpha（预乘）；
- `graphics/sdf_atlas.{hpp,cpp}`：加载 `assets/sdf/ui_icons.{png,json}`（RGBA8 UNORM），
  由 `tools/mtsdf_gen` 烘焙；占用最后一个图片槽，不与业务图片抢号。

因此顶点数与半径、DPI 都无关（圆角矩形 4 顶点，旧几何细分路径已删除）。

### 物理像素网格对齐

布局用浮点逻辑坐标（跨 DPI 结构一致），但**提交时**把图元边界与裁剪对齐到
物理像素网格：`DrawList::snap(v) = round(v * pixel_scale) / pixel_scale`。

- 对齐的是**四条边**，不是「位置取整 + 尺寸取整」：相邻图元共享同一逻辑边界时
  得到同一个整数值，既不留缝也不重叠。
- 不对齐的后果是边缘像素覆盖率不足 1，下层内容会从这一列漏出来
  （叠加面板上那条随移动跳变的亮边）。
- 覆盖：`append_sdf_rect/ring/icon`、`Rectangle`、`Line` 端点、`Sprite`、
  文字基准点（`FontAtlas::append_text`）、`DrawList` 的 clip。
- 布局层（`Node::bounds`）不动，所以同一份 UI 在任何缩放下结构一致；
  `Theme::pixel_snap=false` 可整体关掉（亚像素模式，用于对照）。

## 应用装配（Application）

`xel::Application` 是**组合根**：只负责装配 + 一个标准主循环，不含业务。

```
xel::Application app{{1280, 840, "cosine"}};   // window / vulkan / renderer / ui 全部私有成员
editor = ...(app.ui().root(), app.ui().uisys(), app.gfx())
app.set_overlay(&hud);                        // 应用层 2D 内容（一次）
return app.run([&](float dt) { editor.tick(dt); app.set_scene3d(scene); });
```

- **update 只改状态 不画**：每帧要画的东西（`set_scene3d` / `set_overlay`）是
  引擎持有的状态，绘制在 `render_window()` 里做。这是拖动缩放能实时刷新的前提 ——
  Windows 的 `DefWindowProc` 在拖动边框时会进入自己的模态循环，`glfwPollEvents()`
  拿不回控制权，只有窗口的 `WM_PAINT` 能在拖动期间被派到 →
  引擎在那里面用**上一帧的状态**重画一帧（`dt = 0` 不跑 update 回调）。
- `run(update)` 每轮：`poll_events()` → `update(dt)`（每轮一次）→ 每个窗口 `render_window()`；
  `render_window` = `ensure_current()`（尺寸变了先重建 swapchain）→ `acquire` →
  `begin_frame` → 3D → 应用层 2D → `ui().tick(dt)` → `draw(ui().root())` → `end_frame` → `present`；
  `dt` 取上一帧耗时并夹到 [0, 0.1]；`COSINE_EXIT_AFTER` 在 `run()` 内统一处理，退出前 `device().waitIdle()`。
- 拖动缩放：`Window::set_refresh_handler`（GLFW `glfwSetWindowRefreshCallback`）→
  `Application::refresh_window` → `render_window(dt = 0)`；有 `rendering` 标志防重入。
  最小化（尺寸 0）时 `SwapChain::recreate()` 返回 false 直接跳过该帧 不内部泵事件。
- 对外只有窄接口：`ui()`（UiRuntime）、`gfx()`（RenderBackend，含纹理上传）、`renderer()`（Vulkan 专用：管线/帧循环等调试入口）、`window()`；数据成员全部私有。
- `save_png(path, w, h)`：固定逻辑尺寸离屏导出（内部 `capture` + `write_png`），examples 的导出分支共用它。
- 由此全仓只有 **1 份主循环**（在 `Application::run`）；examples 只写建树 + 每帧回调。
- 回归：`test_window_resize_repaint`（update 不画也能出内容、`clear_scene3d` 真的去掉 3D 批、
  尺寸变化后不跑主循环也会重画一帧）。

## UI 架构

### 控件树与布局

- `children_` + `adopt()` 是唯一挂载入口；`parent` 非拥有指针。
- 布局契约：`measure(constraints)` / `arrange(slot)`；`fixed_size()` 忽略约束；`fills_parent()` 铺满父容器。
- `measure()` 返回**控件自身**尺寸，不得返回内部派生量（如 `ScrollView` 的内容区）；否则父级按小尺寸摆放，`arrange()` 里会再扣一次。
- 主轴（`Vbox`/`Hbox`）尺寸由 `ui/geom/layout_budget.hpp` 的 `resolve_main_axis` 统一解算：
  `pct`/`fill` 先认领预算（总和按认领额压缩到 ≤ 可用），再按 `flex` 分配剩余
  （正增长 / 负收缩，夹在 `min/max`），`margin` 全轴参加计价。
- `stretch` 与 `size_percent`/`fill`/`fixed_size` 互斥；拉伸结果重新 `clamp`，
  `aspect_ratio` 与 `clamp` 一起求解（`apply_aspect_clamp`）。
- 叶子控件用构造期 `preferred_size` 作自然尺寸，`measure()` 不读 `local_.size`（避免拉伸后只涨不缩）。
- 可见性三态 `Display{Flow, Positioned, Hidden}`：`set_visible(false)` 等价 Hidden（不占位），
  `set_absolute(true)` 等价 Positioned（不占流式空间但仍 arrange）。
- 溢出策略 `Overflow{Visible, Clip, Scroll}`；`clips_children()` 由它派生，`content_overflows()` 报告溢出。
- `TabView::measure` 只算当前页；`Splitter::measure` 由 pane 自然尺寸推导，分配尊重子项 `min_size`。
- measure 缓存键是（constraints, 布局轮次）：同轮内 `measure`/`arrange` 共用一次测量，跨轮必然重算；
  `set_theme` 递归失效；`arrange` 只用 `set_geometry` 写几何（不标脏），脏标记传播带早退。
- `UIRoot` 是自由画布：子控件保留局部坐标；顶层同时声明 `fill_x+fill_y` 的子项（应用外壳 Vbox）会直接铺满 root。
- 裸容器（Vbox/Hbox/Grid/Wrap）也跟随 `theme.padding/spacing`，显式 `set_padding/set_spacing` 仍优先。
- 布局字面量收进 `Theme`（dialog/window/splitter/section 一组度量），随 density 缩放。
- 布局内核：`LinearLayout(axis)` 被 `Vbox`/`Hbox` 复用；`ui/layout/layout_utils.hpp` 收敛内容区与 Positioned 子项摆放。
- `Node::LayoutSpec` 是 align/flex/pct/aspect/fill 的只读快照 + 回写转发；`Align::baseline_align()` 支持文字基线对齐。

### 样式

- `StyleRole`（12 种）+ `ControlState`（5 种）+ `TextSize`（3 档）是语义样式入口：
  `Node::visual_style(role, state)`；令牌→角色对照表见 `docs/ui_theme_tokens.md`。
- 过渡按**角色分槽**：`StyleTransition` = `std::array<StyleSlot, 12>`，各角色独立 `from/to/progress`；
  一个控件一帧内可驱动多个角色而不串色。主题 revision 变化时逐槽重建。
  **不变量**：同一帧内一个角色只能用一种状态（需要两种外观时拆角色，如 `Track` / `Thumb`）。
- `transition_ms = 0` 时立即到位；状态变化从本槽当前插值出发，中途反向不跳变。
- 快照安全网：`test_ui_style_snapshot`（角色不串色语义断言 + 深浅两套整幅像素哈希）。
- 主题可变性：`UIContext::set_theme()` 是唯一写入口，revision **per-context**；
  没有全局 `theme_revision()` / `ui::set_theme()`。无 context 的控件回退到只读默认主题。

### 层级与排序

- `Layer{Content, Floating, Modal}`；`Node::layer_paint_order()` 是子项的唯一排序入口（浮层不是单独列表）。
- 排序键：layer 升序 → z 升序（稳定）；绘制正序、命中反序、Tab 正序；`z_index` 仅层内生效。
- 归属：普通控件 `Content`；`Tooltip`/`MenuPopup`/`MenuScrim`/`DropdownList` `Floating`；`Scrim`/模态 `Window`/`DialogHost` `Modal`。

### 模态

- `UIRoot` 维护 `ModalFrame{window, scrim, prev_focus}` 栈；`layout()` 归一化 z（frame i → scrim 2i+1 / window 2i+2）并剔除悬空帧。
- `push_modal(window, with_scrim)`：快照焦点 + 聚焦 `preferred_focus()` → 首个可聚焦 → 窗口自身。
- `pop_modal`：恢复快照（仍在树中且不在被弹出子树内才恢复，否则清空）。
- `dispatch_key`/`dispatch_char` 限定最上层模态子树；`DialogHost` 经 `push_modal(host, with_scrim=false)` 纳入作用域。
- `Scrim`：全屏遮罩（`alpha`/`layer` 可配，`alpha=0` 作透明遮罩），吞掉指针/滚轮/点击/右键/双击/长按，不参与 Tab；`set_on_dismiss` 在点击/滚轮时触发。
- `Window::set_modal` 的置顶与 Esc 是**临时**的：打开前快照，`release_modal` 时还原（不粘住）。

### 窗口

- `Window` 是固定尺寸的浮层：`fixed_size()=true`（`arrange` 只用 slot 定位，不拿 slot.size 覆盖自身）；`clips_children()=true`（绘制与命中裁剪一致）；支持拖动 / 8 向 resize / 折叠 / 最大化。
- 几何统一由 `Window::chrome()` 派生：**标题高 = 字体 line box 高度**（不加 padding），`glyph`/`icon`/`inset`/`resize_margin`/`keep_visible` 同源；**绘制与命中共用这份几何**；折叠/展开图标两臂均为 45°。
- `set_content_inset(px)`（默认 **0**）：内容相对窗口边框的内缩，纯视觉布局。
- resize 命中带由 `theme.resize_margin`（默认 **4px**）决定：不占用内容布局。控件自己覆写 `Node::cursor_at(pos)` 自报光标；`UISystem::pointer_owner_at()` 沿命中链（最深优先）取第一个非 `Arrow` 者，**优于内容子控件命中**，并把它转给 `UiHost::set_cursor`。
- 置顶是插入序语义：`raise()` 把自己移到父容器子项末尾（`Node::raise_child`），不改写兄弟的 `z_index`。
- 关闭：`close()` 只隐藏；`destroy()` 交给 `on_destroy_`，未注册时从 root 延迟移除；`request_close()` 先问 `on_close_`，通过后**延迟到下一次 `layout()`** 才真正 `destroy()`（避免事件派发期间销毁自身）。
- Esc 只在 `esc_closable()` 为真时关闭（模态窗口自动开启，普通窗口默认关闭）。
- 模态期间的置顶与 Esc 是临时的：打开前快照，`release_modal` 时还原。

### 滚动与列表

- `ScrollState`：一维滚动（值/目标/平滑逼近，Smooth/Fast/Line 三档）。
- `ListView`：行列表行为基元——可见行窗口、像素对齐（`snapped_offset`=round）、`append_rows`、`row_at`、`draw_row` 契约。
- 结构重建后恢复滚动用 `restore_scroll(offset, target)`：`set_scroll_offset` 走 `jump_to` 会把 target 拉到当前位置，吃掉进行中的平滑动画。
- `Table` / `TreeView` 继承 `ListView`（滚动、行循环、取整口径收敛到基类）。
- `ScrollView`：二维滚动，两轴各一份 `ScrollState`（与 `ListView` 共用同一套平滑/步长/取整实现）。

### 缩放与坐标

- `graphics::DisplayScale`（`graphics/display_scale.hpp`）是 DPI 的**唯一事实**：`dpr`（framebuffer/window）+ `ui_scale`（COSINE_UI_SCALE），提供 `framebuffer_to_logical`（尺寸）与 `window_to_logical`（输入）两条换算；夹取口径（[0.25, 4]，非法值回退 1.0）只在这里定义一次（`test_display_scale` 锁住）。
- `Application` 持有唯一一份 `DisplayScale`：初始化与视图变化时重取 dpr → `apply_display_scale()` 一次扇出到 `UiRuntime`（root 尺寸 + 渲染/字体）与 `backend::Window`（输入翻译）。
- 输入是**事件源**模型：`backend::Window` 实现 `events::EventSource`（`poll / events / take_viewport / quit / key_down`）。GLFW 回调在 Window 内部翻译成 `InputEvent`，**坐标在翻译期就换成 UI 逻辑坐标**（窗口坐标 ×DR​P ÷ ui_scale，用注入的 `DisplayScale`，不再每个事件重算 framebuffer/window 尺寸），消费者只需 `for (e : src.events()) ui.dispatch(e)`。
  - 主循环用 `Application::poll_events()` 替代平台轮询；GLFW 只出现在 `src/platform/` 与 `src/backend/`（`test_ui_architecture` 的 D7 断言）。
  - 出帧对窗口的全部要求是 `vulkan::WindowState`（`framebuffer_size` / `take_resize_flag` / `quit_requested`）；
    `Window` 实现它。`VulkanContext` 的实例扩展由平台传给构造函数，`Surface` 接管平台建好的 handle。
  - 调试用按住查询走 `EventSource::key_down(KeyCode)`，不再让 demo 自己调平台 API。
- 视图尺寸是**推模型**：`Window` 在 framebuffer 回调里登记，`Application::poll_events()` 转给 `UiRuntime::set_viewport(物理像素)`，tick 时统一落地为 root 逻辑尺寸（不在 dispatch 中途重排）。`ui` 不 include `backend/*`（D6 断言）。
- 光标同理：`UISystem` 只持有 `UiHost::set_cursor` 回调（`ui/system/ui_host.hpp`），`CursorShape` 是 ui 自己的枚举，平台映射留在 app 层。
- `Application::set_ui_scale` 转给 `ui::UiRuntime::set_ui_scale`（**DPI 单一入口**）：夹到 [0.25, 4] 后一次扇出到 root 逻辑尺寸 / 渲染缩放 / 字体栅格化比例；运行时变化触发重布局。
- `ui::UiRuntime`（`ui/system/ui_runtime.hpp`）是 UI 侧的组合根：拥有 root + UISystem，注入宿主能力（`Hooks{set_cursor, set_render_scale}` + 字体图集），**零平台/渲染依赖**（`test_ui_runtime` 只链接 `cosine_ui`，能编过就是约束成立）。无窗口逻辑测试与离屏导出直接用它。
- `UISystem::pointer_pos()` 提供已缓存的逻辑坐标（tooltip 等每帧跟随用）。

## 渲染

- `DrawList`/`DrawBatch`：顶点、scissor、纹理句柄、透明度栈。
- 纹理槽（`graphics/texture.hpp`）：256 个槽，0=White、1=字体图集、2=占位棋盘、3..255=图片。
  句柄 = `(世代 << 9) | (槽号 + 1)`，0=无纹理；槽回收时世代 +1，旧句柄自动失效
  （后端解析到占位槽）。换纹理 = 换批（纹理是批的离散维度）。
- 描述符布局：每帧**一个**描述符集 —— binding 0 相机 UBO + binding 1 是 256 元素的
  `Sampler2D textures[]` 数组，着色器用 push constant 里的槽序号动态索引
  （需要设备特性 `shaderSampledImageArrayDynamicIndexing`）。上传/销毁只改写数组里的一项，
  不再一槽一个 set。
- 纹理由后端分配与回收：`create_texture(w,h,rgba, format, wrap)` / `destroy_texture(handle)`；
  格式可选 `Srgb`（颜色图）/ `Unorm`（数据纹理），寻址可选 `Clamp`（UI 图）/ `Repeat`（平铺）；
  上传时生成完整 mipmap 链（线性 + 三线性）；创建/销毁都先 `waitIdle`。
- 应用层只依赖 `backend::RenderBackend`（`backend/render_backend.hpp`）：
  `begin(clear) → draw(Drawable) → end()`（窗口目标在 `end()` 内 present），
  离屏读回统一为 `capture(Drawable, w, h)`，PNG 写出是不绑后端的 `backend::write_png`。
- 纹理接口也在 `RenderBackend`：`create_texture` / `destroy_texture` / `set_texture_name` /
  `live_texture_count` / `max_texture_slots`，编辑器与示例不需要认识具体 Vulkan 类型。
- 实现：`vulkan::Renderer : RenderBackend`（`set_scale` 同时管投影与字体栅格化）；
  新后端（Null/软件）只需实现该接口，examples 与快照测试不用改。
- 回归：`test_graphics_texture`（句柄编解码、回收后世代失效、失效句柄采到占位棋盘、
  253 槽预算、非 2 的幂 mipmap）。

### 3D 管线

- 与 2D UI 管线并行，二者共用一份 `PipelineCache`（设备级，按 `(颜色格式, 深度格式)` 建变体）。
- 深度：`RenderTarget` 携带 `depth_image/depth_view/depth_format`；交换链每张图像一张深度图
  （图像数 ≥3 与 frames-in-flight=2 不等，共用会竞争），离屏目标自己建。
  深度图创建时一次性转到 `eDepthStencilAttachmentOptimal`，之后每帧由 dynamic rendering 清写。
- 一帧可以有多条管线：`DrawBatch::pipeline` + `PushConstantData`（128 字节载荷上限）
  让 `record_batches` 按批绑管线与推常量。3D 批先于 UI 批（调用顺序即绘制顺序）。
- 推送常量按 pipeline layout 隔离：绑定 push range 不同的管线后 之前推送的值失效。
  所以 UI 的帧级常量在切到 UI 管线时由 `record_batches` 重推（`Renderer::frame_push_`）。
- `DrawList::batch()` 只复用「还没顶点且还没推送常量」的空批：3D 批一旦写入
  `PushConstantData` 就算已提交 否则后面的 UI 批会把它吃掉。
- 深度只在 3D 阶段清；UI 管线 `depth_test=false` 直接叠在上面，所以一帧只需一个 rendering 实例。
- 顶点：`graphics::MeshVertex`（位置/法线/颜色/uv，48 字节）与 2D 的 `Vertex` 完全独立；
  网格一次性上传到 device-local 静态缓冲（`Renderer::create_mesh`），不走每帧 staging。
  拓扑由管线决定（`Mesh::valid()` 不校验索引个数），所以同一份 `Mesh` 可以是三角形或线段。
- 线框：`Scene3D::lines` 单独一条管线（`scene3d_line_pipeline_desc`），
  line-list 拓扑 + 不剔面 + 深度测试开/深度写关 + 负深度偏移避免 z-fighting；
  着色器与实体面共用，靠 `ScenePush::debug.x = Unlit` 关掉光照。
  线宽 >1 需要 `wideLines` 特性：`VulkanContext::wide_lines()` 探测不到时回落 1.0。
- 相机：`graphics::Camera`（透视/正交，右手系，深度 [0,1]）。投影照 GLM 的 Y 向上 NDC，
  再翻 `proj[1][1]` 对齐 Vulkan 的视口；翻转会反转屏幕绕序，所以 3D 管线配
  `front_face=eCounterClockwise`。正交相机沿视线平移不改变屏幕位置（`examples/city`
  用它做等距视角，`test_example_city` 锁这个契约）。
- 顶点色按线性空间参与光照，源色写 sRGB 直觉值 → `graphics::srgb_to_linear`
  （`graphics/color.hpp`）。
- 绕序约定：`graphics::make_box` 的面从外侧看是逆时针。
- 接口：`Renderer::draw_scene3d(Scene3D)` / `capture_scene3d(...)`；应用层只碰
  `graphics::Scene3D`（相机 + 光照 + 网格 + 实体列表 + 线框列表），不认识 Vulkan 类型。
- 无限网格：`Scene3D::grid` 一个 `make_grid_plane` 的大四边形 + 程序化着色器
  （`grid.slang`）算格线与距离渐隐，写深度；先于实体面画所以能被正确遮挡。
  它自带 `GridPush` 推送常量，但与 UI/实体面**共用** descriptor set layout
  （`PipelineDesc::set_layout_key`），所以复用同一批描述符集。
- 程序化噪声：`Scene3D::noises`（`NoiseDraw` = mesh + `NoisePush` 96 字节）用 `noise.slang`
  在 3D 阶段画屏幕空间矩形（`rect` 逻辑坐标 + `viewport` 逻辑尺寸 → NDC），
  不写深度（`depth_test/depth_write=false`）、不剔面，画在实体面 / 线框之后，
  与它们共用 `camera_texture` 描述符布局。六种噪声 / 四种合成 / 五种显示全在片元里，
  同一份 `make_noise_quad` 网格在管线间复用。
- 调试着色：`Scene3D::shading`（`graphics::ShadeMode`：Lambert / Unlit / Normal / Depth / Uv）
  写进 `ScenePush::debug.x`，在 `scene3d.slang` 的片元里分支。线框永远 Unlit。
  Depth 用线性视线距离 `distance(worldPos, cameraPos)` 映射到
  `[debug_depth_near, debug_depth_far]` 窗口（不用原始 z 缓冲：透视下挤在 0.99 以上）。
- 法线矩阵：顶点着色器对 3x3(model) 的列做叉积构造逆转置（Slang 没有 `inverse()`），
  归一化后得到正确世界法线；`Scene3D::naive_normal_matrix` 写 `ScenePush::shading.y`，
  退回 `mul(mat3(model), n)` 仅作对比演示。
- 法线贴图：`MeshDraw::normal_texture` + `Scene3D::normal_map_strength`
  （`ScenePush::texture.y` / `shading.x`）。片元 Lambert 分支用 `ddx/ddy(worldPos)` 与纹理 uv
  的屏幕导数构造 TBN（不需要切线顶点属性），贴图解码 `*2-1` 后缩放 xy 归一化扰动法线；
  Normal 等调试着色不扰动，强度 0 或槽位 0 等价关闭。`ScenePush` 现为 128 字节满额。
- 光照模型：`Scene3D::light_model`（`graphics::LightModel`：Lambert / Half-Lambert / Phong /
  Blinn-Phong / Toon / Flat）+ `light_ambient` / `light_intensity` / `specular_strength` /
  `shininess`，打包进 `ScenePush` 已满 128 字节里的 `debug.w` / `texture.z,w` /
  `shading.z,w`（`ScenePush::texture` 因此改为 float4，槽序号按浮点整数存）。
  默认值（0.38 / 0.72 / Lambert）与原公式一致；Flat 在片元用 `cross(ddy, ddx)` 面法线。
  线框仍走 Unlit 不吃光照模型。
- 回归：`test_graphics_mesh`（CPU 网格/棱拓扑、包围盒、绕序、3D 批不被 UI 批吃掉）、
  `test_graphics_scene3d`（投影与视口占位、+Y 朝向、正面剔除、四种调试着色的模式分发）。
  `test_graphics_noise`（6 种噪声互异、参数生效、平铺周期、5 种显示模式）。
  `test_graphics_normals`（逆转置 vs naive mat3 亮度差、法线贴图开关/强度、Normal 调试不扰动）。
  `test_graphics_lighting`（6 种模型互异、环境光/强度、高光强度与指数）。
  注意离屏目标是 `eR8G8B8A8Srgb`：着色器的线性输出被硬件编码 断言要按 sRGB 算。

## 事件模型

- `InputEvent`（鼠标移动/按下/抬起/滚轮/键盘/字符）。
- 命中返回根到目标的路径；事件从目标向上冒泡，`bool` 返回值表示是否消费。
- 滚轮按**当前坐标重算**命中链（`hovered_` 只在 MouseMove 时更新，仅作命中失败兜底），滚轮同时刷新缓存指针位置。
- 鼠标按下捕获 `pressed_`；抬起仍在同一目标触发 `click`；右键/双击/长按为独立手势。
- 焦点由 `focused_` 管理；Tab/Shift+Tab 循环；焦点环显示时机由 `FocusPolicy`（Keyboard/Always/Never）决定。

## 文本

- `FontAtlas`：UTF-8、CJK、动态字形、逐字号栅格化、DPI 缩放、脏矩形上传。
- 字体来源：`COSINE_CJK_FONT` → 系统字体（Noto CJK / Source Han Sans / 微软雅黑…）→ `default8.png` 回退。

## 动画

- `scene`（Scene/Node/NodeId）、`property`（PropertyId/PropertyValue）、`timeline`（Timeline/Track/Keyframe）、`easing`、`player`。
- `Command`/`CommandStack` 撤销栈。
- 序列化：二进制 `.cosine`（确定性、自校验、可演进），见 `docs/project_format.md`。

## 编辑器

- `document::Document` 是唯一真值：`Project` + `Player` + `CommandStack` + 选中 + dirty + 画布尺寸。
  变更分三类通知（model / structure / selection），面板只读订阅，不存选中副本。
- `app::Shell` 只装配菜单/工具栏/面板/状态栏，菜单按 id 绑定 `ActionMap`；
  工具栏用 `ToolButton`（MTSDF 图标 + 文字），图标来自 `assets/sdf/ui_icons.*`；
  状态栏分段（消息 / 项目名+dirty / 时间 / FPS）；`app::ProjectActions` 独占文件对话框与序列化。
- 用户设置：`EditorSettings` 经 `settings/settings_io` 落盘到用户配置目录；
  面板比例（tree/property/timeline）在关闭时写回，启动时读回。默认使用圆角主题。
- 导出：`app/export` 离屏渲染当前帧（PNG）或整段帧序列，画布按导出尺寸等比缩放，
  画布外用 `export_background` 填充；导出期间像素比例固定 1:1。最近项目存在设置文件里。
- `ActionMap`：`id / label / shortcut / enabled / run` 一份定义，菜单、工具栏、快捷键共用；
  快捷键由 `UISystem::set_global_key_handler` 在 KeyDown 首次派发，输入框聚焦时让路。
- 编辑闭环：添加/删除/重命名节点与导入图片都走 `Command`；`dirty` 由 Document 维护，
  关窗未保存时 `Application::set_close_handler` 先弹确认（可取消）。
- `panels/` 每面板同时是视图与接线（ScenePanel / InspectorPanel / TimelinePanel / PreviewPanel）；
  Inspector 按分组（Node / Transform / Appearance / 类型专属）显隐，字段元数据集中在一张
  行表（label/范围/精度/单位/默认值/读写），拖拽与提交都合成 `SetNodeFieldCommand`。
  `views/` 是依赖 model 的 UI 控件（`namespace xel::ui`，不进 `cosine_ui`）。
  预览：`SceneView` 自带相机（fit / zoom / pan）、画布边框、网格/安全区、选区描边与点击命中；
  工具条提供 Fit / 100% / 缩放切换；画布尺寸/底色与导出参数属于 `ProjectSettings`，随 `.cosine`（v1.2）保存。
- 时间轴：`TimelineView` 按节点分组（可折叠）、缩放与双向滚动、双击轨道加帧、
  右键/Delete 删帧、吸附开关；面板工具条提供时长 / 帧率 / 循环（`SetTimelineOptionsCommand`）
  与增删关键帧按钮。
- 约定：模型改动走 `Document::push`（命令入栈 + 通知）；改结构用 `touch_structure`。
- 测试：`test_editor_document`（文档/命令/通知/画布）、`test_editor_actions`（快捷键解析与派发）、
  `test_editor_inspector`（分组显隐与空选中引导）、`test_editor_settings`（设置往返）；
  预览相机与命中在 `test_ui_scene_view`。

## 工程

- 版本号唯一来源：根 `CMakeLists.txt` 的 `project(cosine VERSION ...)`。
- 测试：`ctest` + ASAN + lavapipe 冒烟。
- 打包：Linux `tar.gz` + Windows `zip`（内置产品本体 `cosine`）。
- 任务管理：`sele`（`sele status` / `sele tree`）；`.sele/` 只通过 sele 命令读写。
