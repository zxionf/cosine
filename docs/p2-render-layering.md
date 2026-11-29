# P2 · 渲染层重构：打破「一个窗口 = 一个 Renderer」

> 起因：P2 本来只是「补全 `RenderBackend` + 拆 `Renderer`」。加上「打破
> window↔renderer 一对一」之后，两件事必须一起设计 —— 拆法取决于要不要多实例。
>
> 本文先给结论，再给证据和分步方案。

---

## 0. 结论

**目标：真多窗口。** 即 `N` 个 GLFW 窗口共享一个 `VkDevice`，各自有 surface / swapchain /
帧时序 / UI 树，共享 pipeline 与字体图集。

「一个窗口 = 一个 Renderer」不是一处耦合，是 **10 个钉子**，分布在三层：

| 层 | 钉子 | 打掉的方式 |
|---|---|---|
| **构造** | `Renderer(context, swapchain)` 强制绑交换链 | 构造只吃 `VulkanContext` |
| **pipeline** | color attachment format 从 `swap_chain_.surface_format()` 读 | **按 `vk::Format` 缓存 pipeline** |
| **帧时序** | `begin_frame` 里 `acquireNextImage`、`end_frame` 里 `presentKHR` | 抽成 `FrameLoop`（owning swapchain） |
| **窗口感知** | `context_.window().quit_requested()` / `was_window_resized()` | 帧时序外移后自然消失 |
| **状态** | `draw_list_` 是成员，一个实例只能录一次 | 改成参数（`render(target, drawable)`） |
| **信号量** | `render_finished_semaphores_` 按交换链图像数分配 | 属 `FrameLoop` |
| **离屏** | 硬编码 `B8G8R8A8Srgb` 来复用交换链 pipeline | 按 format 缓存后自然解除 |
| **字体** | `font_atlas_` 是成员 + 全局 `active_font_atlas()` 单例 | **字体图集上移到设备级，多 renderer 共享** |
| **设备** | `VulkanContext(window)` 把 surface 塞进 device | 单窗口场景可保留（见 §4 范围） |

**推荐落地**：

```
Window            平台（GLFW），surface 的来源
VulkanContext     instance / physical_device / device / queue（不持有 surface）
Surface           per-window：VkSurfaceKHR + 帧缓冲尺寸
SwapChain         per-surface：acquire / present / recreate
RenderTarget      值对象：画到哪里（已有，设计正确，不改）
PipelineCache     设备级：vk::Format → VkPipeline（不可变、可共享、创建昂贵）
Renderer          per-window：descriptor / 图片槽 / 顶点缓冲 / 字体纹理视图
FrameLoop         per-window：fence / semaphore / acquire / present / UBO
FontAtlasOwner    设备级：字体图集 + GPU 纹理（16MB，不因窗口而变）
```

### 资源归属表（多窗口的判定依据）

| 资源 | 归属 | 多窗口下 | 理由 |
|---|---|---|---|
| `VkInstance` / `VkDevice` / `Queue` | `VulkanContext` | **1 份** | GPU 只有一个 |
| `VkPipeline` | `PipelineCache` | **1 份**（按 format 分） | 不可变、无窗口状态、创建昂贵 |
| `VkSurfaceKHR` | `Surface` | per-window | 绑定 GLFW 窗口 |
| `VkSwapchainKHR` | `SwapChain` | per-window | 绑定 surface |
| fence / semaphore / command buffer / UBO / vertex buffer | `FrameLoop` | per-window | per-frame in-flight 状态 |
| `DescriptorSetLayout` / `Pool` | `Renderer` | 可共享 | 描述性，无状态 |
| `VkDescriptorSet` | `Renderer` | per-window | 里面绑着 per-frame UBO |
| `FontAtlas` + 字体纹理 | `FontAtlasOwner` | **1 份** | 字体不因窗口而变 |
| 图片槽（14 张） | `Renderer` | per-window | 绑定在该窗口的 descriptor set 上 |
| `DrawList` | **调用参数** | per-window | 状态机，一帧一录 |
| `UiRuntime` / `UIRoot` | **per-window** | per-window | UI 树属于窗口 |

**`Renderer` 每窗口一个**（共享 device + pipeline cache + font atlas），不全局唯一：
因为 `VkDescriptorSet` 里绑着 per-frame UBO，做成共享需要每帧重分配 set，
复杂度远大于省下的那点内存。

---

## 1. 现状证据

### 1.1 21 处 `swap_chain_` 使用点，分三类

| # | 位置 | 用途 | 归属 |
|---|---|---|---|
| 18-19, 118-126 | 构造、pipeline 的 viewport/extent 初值 | 初始化 | 可去掉（dynamic state 每帧覆盖） |
| 203 | `.pColorAttachmentFormats = &swap_chain_.surface_format().format` | **pipeline 格式** | 必须按 format 缓存 |
| 798-799 | `render_finished_semaphores_.reserve(swap_chain_.images().size())` | 信号量数量 | → `FrameLoop` |
| 806, 831, 851 | `reset_scissor` 的默认 extent | 状态 | → 用 `active_target_.extent` |
| 859-862 | `make_swapchain_target()` | 构造 target | → `FrameLoop` |
| 937, 943 | `acquireNextImage` / `recreate` on out-of-date | 帧时序 | → `FrameLoop` |
| 959-960 | image index 越界检查 | 帧时序 | → `FrameLoop` |
| 991, 997 | `presentKHR` / `recreate` | 帧时序 | → `FrameLoop` |

### 1.2 离屏的隐式耦合

```cpp
// renderer.cpp:1122
// 离屏目标必须与管线创建时的 color attachment 格式一致（swapchain 为 BGRA）。
const vk::Format format = vk::Format::eB8G8R8A8Srgb;
```

离屏被迫用 **BGRA**，只因为 pipeline 是照交换链的格式建的。`R8G8B8A8` 才是导出 PNG
的自然格式（现在还要末尾做一次 `swap(pixels[i], pixels[i+2])`）。
按 format 缓存 pipeline 之后，离屏可以直接用 RGBA，省掉那次逐像素交换。

### 1.3 字体图集的单例假设

```cpp
// renderer.cpp:435
graphics::set_active_font_atlas(&font_atlas_);
// ui/node/node.cpp:63
graphics::FontAtlas* Node::font_atlas() const {
    if (auto* ctx = context()) return ctx->font_atlas;   // 正常路径
    return graphics::active_font_atlas();                 // 全局兜底
}
```

`font_atlas_` 是 `Renderer` 的成员（16MB 纹理 + FreeType face + 全部字形元数据）。
第二个 `Renderer` 就会是第二份。全局指针 `active_font_atlas()` 在多实例下**指向谁**是未定义的
（取决于谁最后构造）。

多 renderer 的前提是：**字体图集上移**，`Renderer` 只是它的一张纹理视图的持有者。

### 1.4 `draw_list_` 是成员

```cpp
void Renderer::begin() { draw_list_.clear(); ... }
void Renderer::draw(const Drawable& d) { d.append_to(draw_list_); }
void Renderer::end() { ... record_batches(command_buffer, target, ...); }
```

`begin/draw/end` 是状态机，隐含「一次只有一个当前 target」。同一个实例无法同时：
- 录主视口 + 录一个缩略图
- 在帧循环里录屏，同时做一次离屏导出（`render_offscreen` 会 `draw_list_.clear()`）

---

## 2. 目标接口

### 2.1 Renderer：只认 target，不认窗口

```cpp
class Renderer
{
public:
    explicit Renderer(VulkanContext& context);        // 不绑 swapchain

    // 一帧的录制与提交。target 由调用方给。
    void render(const RenderTarget& target,
                const graphics::Drawable& drawable,
                glm::vec4 clear_color);

    // 离屏：内部建 image + 读回，不碰帧循环状态。
    std::vector<unsigned char> capture(const graphics::Drawable& drawable,
                                       uint32_t width, uint32_t height,
                                       float pixel_scale);

    // 资源（与 target 无关）
    bool upload_texture(uint32_t slot, uint32_t w, uint32_t h, const unsigned char* rgba);
    void clear_texture(uint32_t slot);
};

private:
    // 关键：pipeline 按输出格式缓存，不再假设只有一个交换链格式。
    struct PipelineSet { vk::raii::Pipeline pipeline; /* ... */ };
    std::unordered_map<vk::Format, PipelineSet> pipelines_;
    const PipelineSet& pipeline_for(vk::Format format);   // 懒创建

    VulkanContext& context_;
};
```

`pipeline_for(format)` 是打掉整组假设的关键：交换链是 BGRA、离屏是 RGBA、将来
HDR 是 R16G16B16A16 —— 各自一个 pipeline，互不干扰。

### 2.2 FrameLoop：拥有交换链的帧时序

```cpp
class FrameLoop
{
public:
    FrameLoop(VulkanContext& context, Renderer& renderer, SwapChain& swap_chain);

    // acquire；失败/过期时返回 false（内部已处理 recreate）
    bool begin_frame();
    // 提交并 present
    void end_frame(glm::vec4 clear_color, const graphics::Drawable& drawable);

    graphics::FrameStats& stats();
};
```

`Renderer` 不再认识 `Window`、不再有 `frame_index_` / `image_index_` / 信号量。

### 2.3 FontAtlas：上移到设备级

```cpp
// 独立的持有者，与 Renderer 解耦
class FontAtlasOwner
{
public:
    explicit FontAtlasOwner(VulkanContext& device);
    graphics::FontAtlas& atlas();
    void sync_texture();       // 脏矩形上传（从 Renderer 搬来）
private:
    graphics::FontAtlas atlas_;
    // GPU 侧：image / view / sampler / revision
};
```

`Renderer` 持有 `FontAtlasOwner&`（不是 `FontAtlas` 值）。
多个 `Renderer` 传同一个 owner → 一份纹理、一份字形缓存。

**`active_font_atlas()` 全局指针可以删掉**：`ui::Node::font_atlas()` 的兜底分支
改为「没有 context 就返回 nullptr」。

### 2.4 RenderBackend：重新定义抽象边界

现在的接口是状态机（`begin/draw/end`），本质是「一个后端一个当前帧」。

改成：

```cpp
class RenderBackend
{
public:
    virtual ~RenderBackend() = default;

    // 窗口帧（可选：纯离屏后端可以 no-op）
    virtual bool begin_frame(glm::vec4 clear_color) = 0;
    virtual void end_frame() = 0;

    // 任意 target 的录制（离屏 / 多视口都走这里）
    virtual void render(const graphics::Drawable& drawable) = 0;

    virtual std::vector<unsigned char> capture(const graphics::Drawable&,
                                               uint32_t w, uint32_t h) = 0;

    virtual graphics::FontAtlas& font_atlas() = 0;
    virtual const graphics::FrameStats& stats() const = 0;
    virtual void set_scale(float) = 0;
};
```

`Application`（或新的 `WindowApp`）持有 `Window` + `VulkanContext` + `SwapChain` +
`FrameLoop` + `Renderer`，把 `begin_frame/end_frame` 接到主循环。

---

## 3. 范围边界

### 3.1 本次支持：**真多窗口**

- `N` 个 GLFW 窗口共享一个 `VkDevice` / `VkQueue` / `VkPipeline` / `FontAtlas`
- 每个窗口：独立 surface、swapchain、帧循环、descriptor set、UI 树
- 主循环遍历所有窗口，各自 poll / 录 / submit / present
- 任一窗口关闭不影响其他窗口；全部关闭时退出

### 3.2 本**不**做

| 不做 | 理由 |
|---|---|
| 跨窗口共享图片槽 | 槽号绑定在那窗口的 descriptor set 上；将来需要时再用共享纹理池 |
| 多线程渲染 | 单线程主循环逐窗口录制；多线程要调队列/同步，另开一轮 |
| 窗口销毁后重建 surface 的异步安全 | 单线程 + `waitIdle` 足够；多线程才有风险 |

---

## 4. 分步实施

按可独立编译、可独立验证的顺序。每步都要 `ctest` 全绿，且前 4 步**不改变任何像素**。

### P2-0 · 拆 `Device` / `Surface`（多窗口地基） ✅

现在 `VulkanContext(window)` 把 instance / device / surface 全绑在一个窗口上。拆成：

```cpp
class VulkanContext            // 设备级，不持有 surface
{
public:
    explicit VulkanContext();              // 只建 instance + debug messenger
    // 用第一个 surface 完成物理设备选择与逻辑设备创建（present 队列族需要 surface 探测）
    void initialize_device(Surface& probe);
};

class Surface                  // per-window
{
public:
    Surface(VulkanContext& context, Window& window);
    vk::SurfaceKHR handle() const;
    vk::Extent2D framebuffer_size() const;   // 替代 glfwGetFramebufferSize 的直接调用
};
```

- `SwapChain(VulkanContext&, Surface&)` —— 不再吃 `Window&`；`recreate()` 从 Surface 取尺寸
- `Application` 持有 `Surface`

**判据**：单窗口行为完全不变；`ctest` 87/87；快照不变。

### P2-1 · pipeline 按 format 缓存（解锁点） ✅

- `create_pipeline()` → `PipelineCache::get(vk::Format)`，懒创建
- `record_batches` / `render_offscreen` 按 target format 选 pipeline
- 离屏改用 `R8G8B8A8Srgb`，删掉末尾 BGRA→RGBA 逐像素交换

**判据**：离屏输出**逐像素相同**（PNG 快照）；新增 `test_render_formats` 同时渲 BGRA 与 RGBA 两个 target。

### P2-2 · 抽 `FrameLoop` ✅

- `begin_frame` / `end_frame` / 信号量 / `make_swapchain_target` / resize 搬到 `FrameLoop`
- `Renderer` 只留 `render(target, drawable, clear)`

**P2-2 已实现**：见 §9。

### P2-3 · 抽 `FontAtlasOwner` ✅

- `font_atlas_` / `font_face_` / 字体纹理 / 脏矩形上传搬出去，设备级共享
- 删 `active_font_atlas()` 全局（`Node::font_atlas()` 兜底改 nullptr）

**判据**：字体像素不变；`grep active_font_atlas` = 0。

### P2-4 · `Application` 多窗口（待做）

```cpp
class Application
{
public:
    struct Options { int width = 1280; int height = 840; std::string title = "xel"; };

    Application(Options first);                      // 沿用：单窗口（examples 不用改）
    WindowHandle create_window(Options);             // 新增：多窗口
    void close_window(WindowHandle);

    ui::UiRuntime& ui(WindowHandle = kMainWindow);
    backend::RenderBackend& gfx(WindowHandle = kMainWindow);

    using FrameFn = std::function<void(float dt)>;
    int run(const FrameFn& = {});                   // 遍历所有窗口
};
```

内部：

```cpp
struct WindowInstance {
    backend::Window window;
    backend::vulkan::Surface surface;
    backend::vulkan::SwapChain swap_chain;
    backend::vulkan::Renderer renderer;
    backend::vulkan::FrameLoop frame_loop;
    ui::UiRuntime ui;
    graphics::DisplayScale scale;
};

backend::vulkan::VulkanContext device_;            // 1 份
backend::vulkan::FontAtlasOwner font_atlas_;       // 1 份
std::vector<std::unique_ptr<WindowInstance>> windows_;
```

**判据**：新示例 `examples/multi_window` 开两个窗口，各有独立 UI 与动画；
关闭任一窗口后另一个仍正常。

### P2-5 · `VulkanResources` ✅

`create_image` / `create_buffer` / `begin_single_time_commands` / `transition_image_layout`
抽成无状态的 RAII 工具类。纯搬家。

### P2-6 · 文档与收尾

- `docs/architecture-review-src.md` 记录 P2 结果
- `.design/SPEC.md` 分层段更新
- `RenderBackend` 注释重写（现在那句「应用层只依赖这个接口」要变成真的）

---

## 5. 风险

| 风险 | 缓解 |
|---|---|
| 改 pipeline 缓存可能改变渲染结果 | 每步后跑 `test_ui_style_snapshot` + `test_ui_render_snapshot`；像素不变才继续 |
| 抽 `FrameLoop` 会动信号量时序 | 严格「只搬家不改逻辑」；ASAN 构建也跑 |
| 字体图集上移会打断 `UiRuntime` 的注入 | `UiRuntime::set_font_atlas` 的调用点只有 `Application` 一处 |
| `VulkanContext` 仍绑 surface | 本次不改（§3.2）；`Renderer` 不依赖它就够了 |

---

## 6. 已定决策

1. **目标场景：真多窗口**（`N` 个窗口共享一个 device）。
2. **`Renderer` 每窗口一个**，共享 `VulkanContext` + `PipelineCache` + `FontAtlasOwner`。
3. **`DrawList` 变成调用参数**，不是 `Renderer` 成员 —— 否则同一实例无法同时服务两个窗口。
4. **`VulkanContext` 不再持有 surface**：构造只建 instance；
   `initialize_device(probe_surface)` 用第一个窗口的 surface 完成设备选择。
5. **图片槽 per-window**：跨窗口共享纹理池留到需要时再做。

## 7. 待确认

1. `Application` 的多窗口 API 形状：`WindowHandle`（不透明整数）还是返回 `WindowInstance*`？
   → 倾向 `WindowHandle`，指针过期时会静默访问已释放对象。
2. 窗口关闭后 `windows_` 里留还是立即 erase？
   → 倾向标记 + `run()` 结束后清理，避免在迭代中删元素。
3. `examples` 是否需要一个真实的 `multi_window` 示例？
   → 需要，否则多窗口能力无法目视验证。

---

## 8. 实施记录

### P2-0 · 拆 Device / Surface ✅

| 文件 | 内容 |
|---|---|
| `backend/vulkan/surface.hpp/.cpp`（新） | per-window `VkSurfaceKHR` + `framebuffer_extent()` + `wait_for_nonzero_extent()` |
| `backend/vulkan/vulkan_context.hpp/.cpp` | 不再持有 surface/window；构造只建 instance + debug；新增 `initialize_device(Surface&)` |
| `backend/vulkan/swap_chain.hpp/.cpp` | `SwapChain(context, surface)`；`recreate()` 从 Surface 取尺寸；新增 `window_quit_requested()` / `take_resize_flag()` |
| `backend/vulkan/renderer.cpp` | 4 处 `context_.window()` → `swap_chain_` 转发；不再直接认识 Window |
| `xel_application.hpp/.cpp` | 新增 `Surface surface_`；`SwapChain`+`Renderer` 移入可延后构造的 `Gfx` 持有者 |

初始化顺序（多窗口的关键约束）：

```cpp
vulkan_context_{},                    // 1. instance + debug（不需要窗口）
surface_{vulkan_context_, window_},   // 2. 用 instance 建 surface
// 构造体内：
vulkan_context_.initialize_device(surface_);   // 3. 用 surface 探出 present 队列族
gfx_ = std::make_unique<Gfx>(vulkan_context_, surface_);  // 4. 交换链 + 渲染器
```

验证：`ctest` 87/87；快照哈希 `66f8c5a8` / `f7ce6094` **未变**；ui_demo / graphics_demo / editor 冒烟正常。

### P2-1 · pipeline 按 format 缓存 ✅

| 位置 | 之前 | 之后 |
|---|---|---|
| pipeline 生命周期 | 构造时 `create_pipeline()` 建一个 | `pipeline_for(vk::Format)` 懒创建并缓存 |
| color attachment format | `swap_chain_.surface_format().format` | 调用方传入的 `color_format` |
| 成员 | `vk::raii::Pipeline pipeline_` | `std::unordered_map<vk::Format, vk::raii::Pipeline> pipelines_` |
| 离屏格式 | `eB8G8R8A8Srgb`（迁就交换链） | **`eR8G8B8A8Srgb`** |
| RGBA 转换 | 读回后逐像素 `swap(R, B)` | **删除**（目标本身就是 RGBA） |

`begin_rendering` 里改成 `bindPipeline(..., *pipeline_for(target.format))` ——
pipeline 现在由 **target 的格式**决定，与「这个 renderer 属于哪个窗口」无关。

**这就是打破单 renderer 假设的解锁点**：交换链（BGRA）与离屏（RGBA）各自拿到正确的
pipeline，同一个 `Renderer` 可以服务任意格式的 target。

验证：`ctest` 87/87（含 `test_graphics_sdf_icon` 的逐像素离屏断言）；
离屏输出与改动前逐像素相同。

### 仍未解除的耦合（P2-2 起处理）

| 残留 | 位置 | 计划 |
|---|---|---|
| `Renderer(context, swapchain)` 构造仍吃交换链 | renderer.cpp:19 | P2-2 抽 `FrameLoop` |
| `create_pipeline_for` 用 `swap_chain_.extent()` 当 viewport 初值 | renderer.cpp | P2-2（dynamic state 每帧覆盖） |
| `draw_list_` 仍是成员 | renderer.hpp | P2-2 改成参数 |
| `font_atlas_` 仍是成员 + `active_font_atlas()` 全局 | renderer.hpp / node.cpp | P2-3 |

---

## 9. P2-2 实施记录 · 抽 `FrameLoop` ✅

### 结果：`Renderer` 不再提及交换链

```
$ grep -c "swap_chain\|SwapChain" src/backend/vulkan/renderer.hpp src/backend/vulkan/renderer.cpp
src/backend/vulkan/renderer.hpp:0
src/backend/vulkan/renderer.cpp:0
```

### 新的职责划分

| 类 | 拥有 | 不碰 |
|---|---|---|
| `VulkanContext` | instance / device / queue | surface、窗口、交换链 |
| `Surface` | per-window `VkSurfaceKHR` + framebuffer 尺寸 | 设备、管线 |
| `SwapChain` | `VkSwapchainKHR` + images/views + recreate | 帧同步、管线 |
| `FrameLoop`（新，189 行） | 交换链引用、fence、信号量、frame/image 索引、acquire/present | 管线、顶点、字体 |
| `Renderer` | pipeline cache、descriptor、图片槽、字体纹理、顶点缓冲、DrawList | **交换链、窗口、acquire/present** |

### 新接口

```cpp
struct FrameContext {              // 一帧的「画到哪里 + 用哪些同步原语」
    RenderTarget target;
    uint32_t frame_index, image_index;
    vk::Semaphore image_available;  // acquire 时已 signal
    vk::Semaphore render_finished;  // 录制后 signal，present 前 wait
    vk::Fence in_flight_fence;      // 已 reset
};

class FrameLoop {
    bool acquire(FrameContext&);    // 等 fence + acquire + 构造 target
    void present(FrameContext&);    // present + out-of-date/resize 处理
};

class Renderer {
    void begin_frame(const FrameContext&, glm::vec4 clear);  // 清 DrawList、置 target
    void draw(const graphics::Drawable&);                    // 收集（可多次）
    void end_frame(const FrameContext&);                     // 录制 + submit
    void render(const FrameContext&, const Drawable&, glm::vec4 clear);  // 三合一
};
```

`Application::run` 现在明确地写出一帧的五个阶段：

```cpp
backend::vulkan::FrameContext frame_ctx;
if (!gfx_->frame_loop.acquire(frame_ctx)) continue;      // 最小化/过期 → 跳过
gfx_->renderer.begin_frame(frame_ctx, window_bg);
if (frame) frame(dt);
ui_.tick(dt);
gfx_->renderer.draw(ui_.root());
gfx_->renderer.end_frame(frame_ctx);                     // 录制 + submit
gfx_->frame_loop.present(frame_ctx);                     // present
```

### `RenderBackend` 收窄为「离屏 + 查询」

删掉了 `begin/draw/end` 三个纯虚（它们本质是窗口帧时序，只有 `Application::run`
用）。现在接口只剩：

```cpp
virtual graphics::FontAtlas& font_atlas() = 0;
virtual const graphics::FrameStats& stats() const = 0;
virtual void set_scale(float) = 0;
virtual std::vector<unsigned char> capture(const Drawable&, uint32_t, uint32_t) = 0;
```

好处：接口不再需要暴露 `RenderTarget`（Vulkan 类型），纯离屏消费者（测试/导出）
可以完全只用它。窗口帧路径由 `Application` 直接驱动 `Renderer`。

### 踩到并修掉的一个 bug

`reset_scissor()` 从「回退到 `swap_chain_.extent()`」改成「读 `active_target_.extent`」后，
`render_offscreen` 在**还没开始帧**时调用它 → `active_target_` 是空 → 裁剪区 0 大小 →
**整张导出图全空**。表现是两个不同的快照测试输出同一个哈希（`bae41dc5`）。

修法：`render_offscreen` 直接按目标尺寸铺满 clip，不用 `reset_scissor()`：

```cpp
draw_list_.set_full_clip({0.0f, 0.0f,
                          static_cast<float>(width) / pixel_scale,
                          static_cast<float>(height) / pixel_scale});
```

> 这是个好例子：像素快照测试在纯重构里抓到了逻辑回归，而单元断言不会。

### 验证

- `ctest` **87/87**
- 快照哈希 `66f8c5a8` / `f7ce6094` **与原值一致**
- `ui_demo` / `graphics_demo` / `editor` 冒烟正常
- `renderer.cpp` 1432 → **1249** 行；`renderer.hpp` 265 → **245**

### 剩余（P2-3 起）

| 残留 | 计划 |
|---|---|
| `font_atlas_` 仍是 `Renderer` 成员 + `active_font_atlas()` 全局 | P2-3 抽 `FontAtlasOwner` |
| `renderer.cpp` 仍 1249 行（pipeline/资源工具混在一起） | P2-5 抽 `VulkanResources` |
| `Application` 仍是单窗口 | P2-4 |

---

## 10. P2-3 / P2-5 实施记录

### 顺序调整：先抽 VulkanResources，再抽 FontAtlasOwner

原计划 P2-3 在前。实际发现 `FontAtlasOwner` 需要 `create_image` / `create_buffer` /
`begin_single_time_commands` / `transition_image_layout` 这些 Renderer 私有工具 ——
不先抽出来，它就得复制一份。所以 **P2-5 提前到 P2-3 之前**。

### P2-5 · `VulkanResources` ✅

```
src/backend/vulkan/vulkan_resources.hpp/.cpp   177 行（新增）
```

无状态纯工具层：image / buffer 创建、单次命令、layout 转换、memory type 查找。
自带一个 `eTransient` command pool（与帧循环的 `eResetCommandBuffer` pool 分开）。

`Renderer` 里 37 处调用改成 `resources_.xxx`。

### P2-3 · `FontAtlasOwner` ✅

```
src/backend/vulkan/font_atlas_owner.hpp/.cpp   186 行（新增）
```

拥有：`graphics::FontAtlas`（16MB 纹理 + FreeType face + 字形缓存）、GPU 纹理、
sampler、脏矩形上传。

```cpp
class FontAtlasOwner {
    graphics::FontAtlas& atlas();
    vk::ImageView view() const;      // descriptor 写 set 用
    vk::Sampler sampler() const;
    void set_pixel_ratio(float);
    void sync_texture();             // 脏矩形上传，每帧调，无变化时空操作
};
```

`Renderer` 从「拥有字体」变成「引用字体」：

| | 之前 | 之后 |
|---|---|---|
| 字体图集 | `Renderer::font_atlas_`（值，每窗口一份） | `FontAtlasOwner`（1 份，共享） |
| 字体纹理/sampler | `Renderer::texture_image_*` | `FontAtlasOwner` |
| 脏矩形上传 | `Renderer::update_font_atlas_texture()` | `FontAtlasOwner::sync_texture()` |
| `renderer.font_atlas()` | 返回成员 | 转发 `fonts_.atlas()` |

### 一次顺序 bug（会被 SegFault 抓到）

`VulkanResources` 构造时要建 command pool，需要 `queue_index()`。但它最初写成
`Application` 的值成员 `resources_{vulkan_context_}` —— **在 `initialize_device()`
之前就构造了**，`queue_index_` 还是 `~0u` → pool 创建失败 → 三个 Vulkan 测试 SegFault。

修法：改成 `std::unique_ptr`，在构造体里 `initialize_device()` 之后创建。

> `VulkanContext` 的两段式初始化（instance → surface → device）意味着**任何依赖设备
> 的对象都不能做值成员**。这条约束现在体现在 `Application` 里三个 `unique_ptr` 上。

### 数字

| 文件 | P0 前 | 现在 |
|---|---|---|
| `renderer.cpp` | 1432 | **922** |
| `renderer.hpp` | 265 | **209** |
| `frame_loop.{hpp,cpp}` | — | 189（新） |
| `vulkan_resources.{hpp,cpp}` | — | 177（新） |
| `font_atlas_owner.{hpp,cpp}` | — | 186（新） |

`Renderer` 从「1432 行的上帝类」变成「922 行的渲染器 + 三个各 ~180 行的专职类」。

### 现在应用层的装配顺序

```cpp
vulkan_context_.initialize_device(surface_);        // 1. instance → surface → device
resources_ = make_unique<VulkanResources>(...);     // 2. 设备级工具
fonts_ = make_unique<FontAtlasOwner>(...);          // 3. 设备级字体（1 份）
gfx_ = make_unique<Gfx>(context, *resources_, *fonts_, surface_);
                                                    // 4. per-window: swapchain + renderer + frameloop
ui_.set_font_atlas(&gfx_->renderer.font_atlas());   // 5. UI 指向共享字体
```

**这就是多窗口需要的全部前提**：`resources_` 和 `fonts_` 是设备级单例，
`Gfx` 是 per-window。P2-4 只需要把 `Gfx` 变成 `std::vector<std::unique_ptr<Gfx>>`
并给每个加一个 `UiRuntime`。

### 验证

- `ctest` **87/87**
- 快照哈希 `66f8c5a8` / `f7ce6094` 未变
- `ui_demo` / `editor` 冒烟正常
