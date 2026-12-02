# src/ 架构复评（UI 之外）

> 上一轮重构把 `ui/` 内部理顺了（单类 `Node`、几何单份、五步分层）。这一轮往下看：
> `ui/` 之下的 10437 行（`ui/` 自身 14041 行）分层是否成立。
>
> `ui/` 不作为改造对象，但它是最锋利的**探针**：UI 是纯 CPU 的布局+绘制指令层，
> 任何它被迫依赖的东西，都是下层分错了。

---

## 0. 结论摘要

| # | 问题 | 证据 | 成本 | 收益 |
|---|---|---|---|---|
| **P0-1** ✅ | `graphics/vertex.hpp` 公开 `#include <vulkan/vulkan.hpp>` | **250 个 obj 里 117 个依赖 vulkan.hpp（47%）**；`ui/containers/vbox.cpp` 的 405 个依赖里就有它 | 2 文件 / ~30 行 | graphics 层零 GPU 依赖，近半编译单元减负 |
| **P0-2** ✅ | 基础图元反向依赖字体 | `Rectangle`/`Line`/`Triangle` 为了一个白像素 UV `include "font_atlas.hpp"`，靠全局 `active_font_atlas()` | 4 文件 | 删掉一个全局可变状态；`TextureSlot::White` 本来就是为此存在的 |
| **P0-3** ✅ | `Renderer` 有 6 个零引用 API + 注释掉的成员 | `draw_rect`/`draw_line`/`draw_char`/`draw_text`/`draw_rect_uv`/`vertices_count` 全 0 调用 | 删代码 | -80 行，少一条误导后来者的旧路径 |
| **P1-1** ✅ | `anim/` 名不符实 | 2119 行里只有 ~206 行（`easing` + `player`）是动画；`scene`/`timeline`/`property`/`command`/`serialize` 是**领域模型 + 持久化** | 移动文件 | 名字即文档；`cosine_anim` 不再被 UI 拖着 |
| **P1-2** ✅ | `ui/views/` 里混着应用业务 | `scene_view.hpp` → `anim/scene.hpp`，`timeline_view.hpp` → `anim/timeline.hpp`；`cosine_ui` PUBLIC 链 `cosine_anim` | 3 文件搬家 | UI 框架与编辑器领域模型解耦 |
| **P2-1** | 渲染后端抽象名存实亡 | `render_backend.hpp` 说「应用层只依赖这个接口」，但 `xel_application.hpp` include 3 个 vulkan 头并持有 `VulkanContext`/`SwapChain`/`Renderer` | 接口或实现二选一 | 消除"假的抽象" |
| **P2-2** | `Renderer` 是 1432 行的上帝类 | 8 类职责：Vulkan 资源、帧循环、字体后端、图片槽、离屏渲染、老绘制 API、帧统计、PNG 转发 | 拆 3–4 个类 | 可测试性 |
| **P3** ✅ | `cosine_ui` 链了用不到的 `glfw` | `grep glfw src/ui/` 只有一行注释 | 1 行 CMake | 依赖图诚实 |

---

## 1. 现状盘点

### 1.1 目录 × 规模 × 真实职责

| 目录 | 行数 | 文件 | 真实职责 | 名字准吗 |
|---|---|---|---|---|
| `src/*.cpp` | 224 | 2 | `Application`（组合根 + 主循环） | — |
| `src/anim/` | 2119 | 15 | **领域模型**（scene/timeline/property/command）+ **持久化**（serialize 641 行）+ 动画（easing/player） | ❌ 差一半 |
| `src/backend/` | 652 | 6 | 平台窗口（`window` 337）+ 抽象接口（`render_backend` 48）+ 两个工具（`asset_path` 106、`png_writer` 22） | ❌ 杂物 |
| `src/backend/vulkan/` | 2171 | 7 | Vulkan 上下文（210）+ swapchain（142）+ **渲染器（1432+265）** | ✅ |
| `src/cosine/` | 2898 | 13 | 编辑器外壳（`editor` 967、`debug_window` 539、`settings` 394、`resource_browser` 372） | ✅ |
| `src/events/` | 151 | 3 | 输入事件 + `EventSource` 抽象 | ✅ |
| `src/graphics/` | 2222 | 20 | 混了 4 类东西（见 §1.3） | ❌ |
| `src/shaders/` | — | 1 | `ui.slang`，被 backend 引用 | ❌ 悬空 |

### 1.2 实际 target 依赖图

```
cosine (exe)
└── cosine_editor            src/cosine/
    ├── cosine_app           src/xel_application
    │   ├── cosine_ui        src/ui/          ← PUBLIC 链 cosine_anim（只有 2 个头用）
    │   │   ├── cosine_text  src/graphics/ 的 4 个 cpp
    │   │   └── cosine_anim                  ← PUBLIC，UI 框架被领域模型绑死
    │   └── cosine_backend   src/backend/ + src/events/(纯头) + src/graphics/(纯头)
    └── cosine_anim
```

三个结构问题：

1. **`graphics/` 没有 target**。4 个字体 cpp 塞进 `cosine_text`，其余 16 个纯头文件靠
   `PUBLIC include` 漂在各 target 的搜索路径里 —— 谁都能 include 谁，**没有编译期约束**。
2. **`events/` 没有 target**，靠 `cosine_backend` 的 include 路径蹭进去。
3. **`cosine_ui` 链 `glfw`**（PRIVATE），但 UI 层零 GLFW 引用。

### 1.3 `graphics/` 是杂物间

| 类别 | 文件 | 应该在哪 |
|---|---|---|
| GPU 顶点契约 | `vertex.hpp`(67) `drawable.hpp`(227) | graphics ✅ 但不该含 vulkan.hpp |
| 图元 | `rectangle` `line` `triangle` `sprite` `box` `sdf` | graphics ✅ |
| 字体 | `font_atlas`(503) `font_atlas_builder` `font_face` `sdf_atlas` | graphics ✅ 但独立 target |
| **显示/DPI** | `display_scale.hpp` | ❌ 被 `backend/window` + `ui` + `app` 三方用，是**平台**概念 |
| **编码工具** | `utf8.hpp` | ❌ 纯工具，与图形无关 |
| **统计** | `frame_stats.hpp` | ✅（`collect_draw_stats` 吃 `DrawList`） |
| **调试** | `text_debug.hpp` | ✅ |

`display_scale.hpp` 放 graphics 的后果：`events/event_source.hpp` 的实现（`window.hpp`）
依赖 graphics —— 平台层←图形层，方向反了。

---

## 2. 逐条诊断

### P0-1 · `vertex.hpp` 把 Vulkan 拖进了每一层 ✅

```cpp
// src/graphics/vertex.hpp —— 现状
#include <vulkan/vulkan.hpp>     // ← 为了下面两个函数
...
    static vk::VertexInputBindingDescription get_binding_description();
    static std::array<vk::VertexInputAttributeDescription, 6> get_attribute_description();
```

传递链：`ui/node/node.hpp` → `graphics/drawable.hpp` → `vertex.hpp` → `vulkan.hpp`。

**实证**（`ninja -t deps`）：

| 指标 | 数值 |
|---|---|
| 编译单元总数 | 250 |
| 其中依赖 `vulkan.hpp` | **117（47%）** |
| `ui/containers/vbox.cpp` 的依赖条目 | 405 条，含 `vulkan.hpp` + `vulkan.h` + `vk_platform.h` |

`cosine_ui` 的 12 个 cpp、几乎全部 `test_ui_*`、全部 `examples/*` 都在解析一份
1MB、几千个类型的 GPU 头，只为了 `sizeof(Vertex)` 和 6 个 offset。

**影响**：不只是编译时间。它让「UI 层不知道 GPU」这句话在编译图上不成立 —— 任何人
在 `vertex.hpp` 里看到一个 `vk::` 类型，就会以为 UI 可以碰 GPU。

**修法**（唯一正解：把 GPU 描述符搬去 backend）：

```cpp
// src/graphics/vertex.hpp —— 改后：纯 POD + 布局断言
#pragma once
#include <glm/glm.hpp>
#include <cstdint>

namespace xel::graphics
{
enum class VertexKind : std::uint32_t { Sprite = 0, Rect = 1, Ring = 2, Atlas = 3 };

struct Vertex
{
    glm::vec2 pos;
    glm::vec4 color;
    glm::vec2 uv;
    glm::vec2 half{0.0f, 0.0f};
    glm::vec2 extra{0.0f, 0.0f};
    std::uint32_t kind = 0;
};

// 顶点布局是 GPU 契约，但断言不需要 GPU 头：offsetof 就够。
static_assert(sizeof(Vertex) == 52);
static_assert(offsetof(Vertex, color) == 8);
static_assert(offsetof(Vertex, kind) == 48);
}
```

```cpp
// src/backend/vulkan/vertex_layout.hpp —— 新文件，只被 renderer 用
namespace xel::backend::vulkan
{
inline vk::VertexInputBindingDescription vertex_binding();
inline std::array<vk::VertexInputAttributeDescription, 6> vertex_attributes();
}
```

顺带解锁：`cosine_text` 不再需要 `PUBLIC Vulkan::Headers`，`graphics/` 彻底零 GPU。

**判据**：
- `ninja -t deps | grep -c vulkan.hpp` 从 117 降到「backend/vulkan + 2 个测试」（~15）
- `grep -rn "<vulkan/" src/graphics src/ui src/events` 零命中
- `ctest` 全绿、快照不变（纯编译期重构）

---

### P0-2 · 基础图元为了一个白像素依赖整个字体库 ✅

```cpp
// src/graphics/shapes/rectangle.hpp —— 现状
#include "font_atlas.hpp"                                    // ← 为了这个
...
const glm::vec2 uv = active_font_atlas() ? active_font_atlas()->white_uv() : glm::vec2{0.0f};
```

三个问题叠在一起：

1. **依赖倒置**：`Rectangle` 是最底层的图元，却依赖 FreeType 编译产物。
2. **全局可变状态**：`active_font_atlas()` 是进程级裸指针，`Renderer` 构造时 `set_active_font_atlas`。
   它让「画一个矩形」的结果取决于**之前谁初始化过字体**。
3. **退化为 `uv(0,0)`**：无字体环境下矩形会采样到纹理角落（可能是某个字形的像素），
   这是个沉默的 bug，不是明确的失败。

而 `TextureSlot::White = 0` 就是为此存在的 —— `Renderer::create_white_texture()`
创建了一张 1×1 全白 RGBA8，且已绑定到 descriptor slot 0（`renderer.cpp:738`）。

**修法**：

```cpp
// rectangle.hpp / line.hpp / triangle.hpp / box.hpp
list.set_texture(TextureSlot::White);
const glm::vec2 uv{0.5f, 0.5f};   // 1×1 纹理的中心，任何滤波都稳定
```

然后 `active_font_atlas()` / `set_active_font_atlas()` 可以整个删掉
（`FontAtlas` 已经有 `white_uv()`，但那是给"只有一张字体纹理"的旧设计用的）。

**判据**：`grep -rn "active_font_atlas" src/` 零命中；`test_graphics_*` 与快照不变。

---

### P0-3 · `Renderer` 的死代码 ✅

| API | 外部调用点 | 与什么重复 |
|---|---|---|
| `draw_rect` | **0** | `graphics::Rectangle` |
| `draw_rect_uv` | **0** | `graphics::Sprite` |
| `draw_line` | **0** | `graphics::Line` |
| `draw_triangle` | **0** | `graphics::Triangle` |
| `draw_char` / `draw_text` | **0** | `FontAtlas::append_text` |
| `write_png`（静态转发） | **0** | `backend::write_png` |
| `vertices_count` / `indices_count` | **0** | `FrameStats::draw` |

外加 `renderer.hpp:212-215` 四行注释掉的 buffer 成员、`renderer.hpp` 里
`using Vertex = graphics::Vertex;` 的全局别名。

**判据**：`renderer.hpp` 从 265 行降到 ~200；`ctest` 全绿。

同时清理：`src/ui/widgets/`（空目录）、`src/CMakeLists.txt:146-147`（`# add_executable(ex3 ...)`）。

---

### P1-1 · `anim/` 装了两个不同的东西

| 文件 | 行数 | 真实职责 |
|---|---|---|
| `serialize.cpp` | 612 | **JSON 持久化** |
| `command.cpp` | 230 | **撤销/重做命令** |
| `scene.cpp` | 243 | **场景数据模型** |
| `timeline.cpp` | 171 | 时间轴（模型 + 求值） |
| `property.cpp` | 63 | 属性系统 |
| `player.cpp` | 49 | 播放器 |
| `easing.cpp` | 60 | 缓动曲线 |
| 头文件 | 691 | |

**~1148 行是领域模型/持久化，~280 行是动画**。而且 `player.cpp` 只有 49 行 ——
动画本身是最薄的一层。

**修法**：

```
src/model/     scene, property, command, serialize, project   （+ 5 个头）
src/anim/      easing, player, timeline
```

`timeline` 是边界情况：它是「数据 + 求值」，两边都沾。**建议归 `model/`**
（它是可序列化的数据），`anim/` 只留「给定 time → 产出属性值」的纯函数。

**收益**：`ui/views/timeline_view` 要的是 `model::Timeline`，不是动画播放；
拆分后 `cosine_ui` 的 anim 依赖自然消失（配合 P1-2）。

---

### P1-2 · `ui/views/` 里混着应用业务

```cpp
// src/ui/views/scene_view.hpp
#include "anim/scene.hpp"        // ← UI 框架依赖编辑器领域模型
```
```cpp
// src/ui/views/timeline_view.hpp
#include "anim/timeline.hpp"
```

`SceneView`（184 行）和 `TimelineView`（548 行）是**编辑器专用视图**：它们知道
`scene::Node`、`timeline::Track`、图层语义。通用 UI 框架不该认识这些。
`ui/core/preview_ruler.hpp`（158 行）同理。

**修法**：搬到 `src/cosine/views/`（或 `cosine/scene_view.hpp`）。
`ui/views/` 只留真正通用的：`list_view`(203) `table`(331) `tree_view`(517) `file_browser`(422)。

> `file_browser` 是边界情况（它读文件系统）。可以留 ui/views，也可以在
> `ui/views` 里定义接口、实现放应用层。**先不动**，因为它是可复用的通用组件。

**收益**：`cosine_ui` 从 `PUBLIC cosine_anim` 降为不依赖 → target 图少一条边。

---

### P2-1 · 渲染后端抽象名存实亡

`render_backend.hpp` 的承诺：

> 应用层只依赖这个接口，不依赖 Vulkan […] 将来接 NullBackend / 软件光栅也只需实现本接口。

实际：

```cpp
// src/xel_application.hpp
#include "backend/vulkan/vulkan_context.hpp"   // ← 具体类型
#include "backend/vulkan/swap_chain.hpp"
#include "backend/vulkan/renderer.hpp"
...
    backend::vulkan::VulkanContext vulkan_context_;   // ← 成员是具体类型
    backend::vulkan::SwapChain swap_chain_;
    backend::vulkan::Renderer renderer_;
```

外加 `src/cosine/` 三个文件直接 `include "backend/vulkan/renderer.hpp"`
（`texture_cache.hpp`、`resource_browser.hpp`、`editor.hpp`）。

**两条路，必须选一条**：

**(a) 承认单一后端，删掉抽象**

- 删 `render_backend.hpp`，`RenderBackend&` 换回 `Renderer&`
- 收益：少 48 行 + 一层虚调用 + 一个"假的"承诺
- 代价：将来接第二后端要重做
- 适用：如果近期没有第二后端的计划

**(b) 把抽象做实**

```cpp
class RenderBackend
{
public:
    virtual ~RenderBackend() = default;
    virtual graphics::FontAtlas& font_atlas() = 0;
    virtual const graphics::FrameStats& stats() const = 0;
    virtual void set_scale(float) = 0;
    virtual void begin(glm::vec4 clear_color) = 0;
    virtual void draw(const graphics::Drawable&) = 0;
    virtual void end() = 0;
    virtual std::vector<unsigned char> capture(...) = 0;
    // 新增：把现在漏出去的三件事收回来
    virtual bool upload_texture(uint32_t slot, uint32_t w, uint32_t h, const unsigned char* rgba) = 0;
    virtual void clear_texture(uint32_t slot) = 0;
    virtual uint32_t max_image_slots() const = 0;
    virtual void wait_idle() = 0;
};

// 工厂：唯一的 Vulkan 名字出现处
std::unique_ptr<RenderBackend> make_render_backend(backend::Window& window);
```

`Application` 持有 `std::unique_ptr<RenderBackend>`，`run()` 里
`vulkan_context_.device().waitIdle()` → `gfx().wait_idle()`，`renderer()` 删掉，
`cosine/` 三处改用 `gfx()`。

**建议 (b)**：`test/` 和 `examples/` 已经只用 `gfx()` 了，说明抽象的形状是对的，
只是没走完。补 4 个纯虚函数 + 一个工厂，比删掉更值。

**判据**：`grep -rn "backend/vulkan" src/cosine src/xel_application.hpp src/ui` 零命中。

---

### P2-2 · `Renderer` 的 8 类职责

1432 行 + 265 行头。职责清单：

| 职责 | 行数（估） | 单独成类？ |
|---|---|---|
| Vulkan 资源工具（`create_image/buffer/memory/view`、单次命令、layout 转换） | ~250 | ✅ → `VulkanResources` |
| 帧循环（`begin_frame`/`end_frame`/sync objects/acquire-present） | ~200 | ✅ → `FrameLoop` |
| 字体后端（`create_texture_image`、`update_font_atlas_texture` 脏矩形） | ~120 | ✅ → `FontTexture` |
| 图片槽（`upload_texture`/`clear_texture`/placeholder/descriptor 回写） | ~120 | ✅ → `ImageSlots` |
| 离屏渲染（`render_offscreen`） | ~90 | 可留 |
| batching / 顶点上传（`upload_vertex_data`/`record_batches`） | ~130 | 核心，留 |
| pipeline / descriptor 装配 | ~300 | 核心，留 |
| 死 API（P0-3） | ~80 | 删 |

**不要一次性大拆**。按依赖顺序抽：`VulkanResources`（无状态、最好抽）→
`FontTexture` → `ImageSlots`。每抽一个 `ctest` 一遍。

**判据**：`renderer.cpp` 降到 ~700 行；`ctest` 全绿（这条改动**不该改变任何像素**）。

---

### P3 · `cosine_ui` 的幽灵依赖

```cmake
target_link_libraries(cosine_ui
    PUBLIC
        cosine_text
        cosine_anim          # ← P1-2 之后应该消失
        glm::glm
    PRIVATE
        glfw                 # ← 零引用，纯幽灵
        Vulkan::Vulkan       # ← 只因为 vertex.hpp 间接需要
)
```

`grep -rn "glfw" src/ui/` 只有一行注释提到「GLFW 窗口」这个词。
`Vulkan::Vulkan` 在 P0-1 之后也不需要（只有 `Vulkan::Headers`，且只在 backend）。

**判据**：`cosine_ui` 的 `target_link_libraries` 只剩 `cosine_text` + `glm::glm`。

---

## 3. 目标结构

```
src/
├── core/            display_scale.hpp  utf8.hpp            ← 新：与图形无关的纯值/工具
├── graphics/        vertex  drawable  frame_stats          ← 零 GPU 依赖
│   ├── shapes/      rectangle  line  triangle  sprite  box  sdf
│   └── text/        font_atlas  font_face  sdf_atlas  text_debug
├── events/          event  event_source  key_code           ← 有 target 了
├── model/           scene  property  command  serialize  project   ← 从 anim/ 拆出
├── anim/            easing  player  timeline
├── platform/        window（GLFW）  asset_path  png_writer
├── vulkan/          context  swap_chain  renderer(+3 个拆出的类)  vertex_layout
├── app/             xel_application（RenderBackend 接口 + 工厂放这里）
├── ui/              （不动，但不再依赖 model/）
├── editor/          （原 cosine/，含搬来的 scene_view/timeline_view/preview_ruler）
└── shaders/
```

CMake target：

```
cosine_core      INTERFACE   core
cosine_graphics  INTERFACE   graphics（零 GPU、零 FreeType）
cosine_text      STATIC      graphics/text + FreeType
cosine_events    INTERFACE   events
cosine_model     STATIC      model（只依赖 glm）
cosine_anim      STATIC      anim（依赖 model）
cosine_ui        STATIC      ui（依赖 graphics + text + events）   ← 无 model!
cosine_backend   STATIC      platform + vulkan                     ← 唯一碰 Vulkan 的
cosine_app       STATIC      app
cosine_editor    STATIC      editor
```

关键收益：**依赖图变成一条链**，`ui` 与 `model` 之间不再有边。

P3 已落地：`core/`（display_scale / utf8）、`platform/`（window / asset_path / png_writer）、
`graphics/{shapes,text}/` 分目录，`cosine_core` / `cosine_graphics` / `cosine_events` 三个 target 就位。
仍未做：`backend/vulkan/` → `vulkan/`、`app/`、`editor/` 改名。

---

## 4. 分阶段执行

| 阶段 | 内容 | 风险 | 可独立验证 | 状态 |
|---|---|---|---|---|
| **P0** | vertex.hpp 去 vulkan、图元换 White 槽、删死代码与空目录 | 极低（纯编译期/等价替换） | 快照不变 | ✅ **完成**（见 §7） |
| **P1** | 拆 `model/`、搬领域视图到 editor、`cosine_ui` 解依赖 | 低（只动文件位置） | `ctest` 全绿 | ✅ **完成**（见 §8） |
| **P2** | `RenderBackend` 补全 + 工厂；`Renderer` 抽 3 个类 | 中（碰 Vulkan 生命周期） | 快照不变 | 进行中：接口已补全，工厂未做 |
| **P3** | `core/`、`platform/`、`graphics/` 再细分 target | 低（只动 CMake 路径） | `ctest` 全绿 | ✅ **完成**：`core/`、`platform/` 归位，新增 `cosine_core` / `cosine_graphics` / `cosine_events`（仍不是最终图层树，见 §3） |

每个阶段单独一个 commit，P2 之前的所有阶段**都不应改变任何像素**
（`test_ui_style_snapshot` / `test_ui_render_snapshot` 基线不动）。

### 验证命令

```bash
cd build && cmake --build . -j 8 && ctest --output-on-failure

# P0 的硬指标
ninja -t deps | awk '/vulkan\.hpp/{print}' | wc -l          # 117 → ~15
grep -rn "<vulkan/" src/graphics src/ui src/events | wc -l   # 1 → 0
grep -rn "active_font_atlas" src/ | wc -l                    # 多处 → 0

# P1 的硬指标
grep -rn '"anim/' src/ui/ | wc -l                            # 2 → 0
grep -n "cosine_anim" src/CMakeLists.txt                     # ui 段消失

# P2 的硬指标
grep -rn "backend/vulkan" src/cosine src/xel_application.hpp | wc -l   # 4 → 0
wc -l src/backend/vulkan/renderer.cpp                        # 1432 → ~700
```

---

## 5. 风险与不做的事

| 风险 | 说明 |
|---|---|
| P1 搬文件会打断在途分支 | 用 `git mv` 保留历史；`cosine/CMakeLists.txt` 一起改，一次提交 |
| P2 拆 Renderer 可能引入同步 bug | 严格「只搬不改逻辑」；每抽一个类跑一次 `ctest`；ASAN 构建也跑 |
| P3 改 target 结构会动所有测试的链接 | 放在最后，且只改 CMake 不改代码 |

**明确不做**：

- **不重写 `Renderer` 的 Vulkan 用法**。它是能跑的、经过 NV 实测的代码；只做「搬家」，不做「现代化」。
- **不给 `graphics/` 引入第二个后端**（软件光栅）。`RenderBackend` 接口补全只是让
  `Application` 不再直接持有 Vulkan 类型，不是为了接第二后端。
- **不动 `ui/` 内部结构**。它刚重构完，这轮的收益全在它下面。
- **不引入 namespace 重命名**。`xel::scene` 已经在 `anim/` 下但叫 `scene`，改名会
  影响序列化/测试，先只动目录。（`model/` 里保留 `namespace xel::scene`。）

---

## 6. 待确认

1. **P2-1 选 (a) 删抽象还是 (b) 做实**？(b) 需要改 `src/cosine/` 三处调用，
   但换来「`Application` 头里零 Vulkan」。(a) 更省事。
   → 倾向 (b)，因为 `examples/`/`test/` 的用法已经证明了正确形状。
2. **`timeline` 归 `model/` 还是 `anim/`**？它是可序列化数据 + 求值函数。
   → 倾向 `model/`，让 `anim/` 只剩 `easing` + `player`（109 行）。
3. **`ui/views/file_browser` 留不留**？它读文件系统，严格说也是应用层。
   → 先留，等 P1 之后再评估。
4. **`src/cosine/` 要不要改名 `src/editor/`**？现在 `cosine/cosine` 与项目同名，
   `add_executable(cosine main.cpp)` 在 `src/cosine/` 下，读起来容易混。

---

参考：
- `.design/SPEC.md`（当前的包结构与分层事实）
- `docs/ui_architecture.md`（UI 层的五步分层，本轮不动）
- `docs/todo-fntmsdf.md`（文字 MSDF，会影响 `graphics/text/` 的 target 划分）

---

## 7. P0 实施记录

### 实测结果

| 指标 | 之前 | 之后 |
|---|---|---|
| 依赖 `vulkan.hpp` 的编译单元 | **117 / 250** | **18**（backend/vulkan 3 + app/editor 4 + 4 个测试 + 5 个 main + 2 个遗留在 cosine） |
| `grep -rn "<vulkan/" src/graphics src/ui src/events` | 1 | **0** |
| 图元（`rectangle`/`line`/`triangle`/`sdf`）对 `font_atlas.hpp` 的依赖 | 3 个 include + 4 处 `active_font_atlas()` | **0** |
| `renderer.hpp` 行数 | 265 | **243** |
| `renderer.cpp` 行数 | 1432 | **1332** |
| 代码净变化 | — | **-181 / +56（净 -125 行）** |
| `ctest` | 87/87 | **87/87** |
| 快照基线 | `c62e55ea` / `66f8c5a8` | **不变**（等价重构） |
| `vbox.cpp` 单文件编译 | — | **164 ms**（新基线） |

### 具体改动

**P0-1 · 顶点去 GPU 头**

- `src/graphics/vertex.hpp`：删 `#include <vulkan/vulkan.hpp>` 与两个 `get_*_description()`，
  只留 POD + `offsetof` 断言（`<cstddef>` / `<cstdint>` 替代）
- 新增 `src/backend/vulkan/vertex_layout.hpp`：`vertex_binding_description()` /
  `vertex_attribute_descriptions()`，只被 renderer 用
- `renderer.cpp` 改用新函数；`test_graphics_sdf.cpp` 的布局断言同步改
- `src/CMakeLists.txt`：`cosine_text` 不再 `PUBLIC Vulkan::Headers`

> 剩下 18 个里，`xel_application.cpp` + `cosine/{editor,resource_browser,settings_window,texture_cache}`
> 的 5 个是 P2 要解决的（后端接口），其余都是 backend/vulkan 自身、测试和 exe 的 main。

**P0-2 · 图元脱离字体**

- `drawable.hpp` 新增 `inline constexpr glm::vec2 kWhiteUv{0.5f, 0.5f}`（1×1 白纹理中心）
- `rectangle.hpp` / `line.hpp` / `triangle.hpp`：`TextureSlot::Texture` → `White`，
  uv 用 `kWhiteUv`，删 `#include "font_atlas.hpp"`
- `sdf.hpp`：`append_sdf_rect` / `append_sdf_ring` 也改 White 槽 —— 它们**根本不采样纹理**，
  原来跟着字体槽走反而会与 `Rectangle` 分成两个 batch
- `active_font_atlas()` **保留**：`ui::Node::font_atlas()` 用它做排版测量（`node.cpp:63`），
  那是正当用途；只是图元不再碰它
- `test_ui_image.cpp` 的「底板使用字体图集槽」断言改为 White

**P0-3 · 删死代码**

- `Renderer` 删 `draw_line`/`draw_rect`/`draw_rect_uv`/`draw_triangle`/`draw_char`/`draw_text`
  （全部 0 外部调用，与 `graphics::*` 图元功能重叠）、`write_png` 静态转发、
  `vertices_count`/`indices_count`、`using Vertex = graphics::Vertex`
- `renderer.hpp` 删两处注释掉的 buffer 声明（`create_vertex_buffer` 等 4 行）
- 删空目录 `src/ui/widgets/`
- `src/CMakeLists.txt` 删注释掉的 `ex3` target

### 留给 P1 的一处不一致

`ui/views/scene_view.hpp:68` 与 `ui/views/timeline_view.hpp:479` 仍在用
`TextureSlot::Texture` + `white_uv()` 画纯色块。功能正确（两者都采样纯白），
但它们与 `Rectangle` 不同槽 → **不会合批**。P1 把这两个文件搬去 `editor/` 时
一并改成 `TextureSlot::White` + `kWhiteUv`。

---

## 8. P1 实施记录

### 与原计划的一处偏差

文档 §6 待确认 2 在「`timeline` 归 `model/` 还是 `anim/`」上倾向拆两层
（`model/` + `anim/`）。**实际执行时改成单层 `anim/` → `model/` 整体改名**，原因：

| | 拆两层 | 单层改名（实际采用） |
|---|---|---|
| `model/` | scene/property/command/serialize/project | 全部 15 个文件 |
| `anim/` | easing/player/timeline | —— |
| `anim/` 剩余体量 | **108 行**（player） | —— |
| namespace 改动 | 保留 `xel::anim` 会与目录名冲突 | 一次换干净 |
| 认知成本 | 两个目录 + 一个「动画层只有 108 行」的怪现象 | 一个目录 |

拆完后 `anim/` 只剩 `player`（49 行 + 59 行头），不构成一层。而 `timeline` 是
`project`/`serialize`/`command`/`player` 的共同依赖，**必须在 `model/`**，所以
「model 管数据、anim 管播放」这条边界实际上划不出来 —— 除 `player` 外的所有
东西都必须是 `model`。

**决定**：目录 `anim/` → `model/`，namespace `xel::anim` → `xel::model`，
`xel::scene` 保持不变（它本来就叫 scene）。

### 实测结果

| 指标 | 之前 | 之后 |
|---|---|---|
| `src/ui/` 对 `model` 的依赖 | 2 处 include + CMake PUBLIC 边 | **0** |
| `cosine_ui` 的链接项 | `cosine_text` + `cosine_anim` + `glm` + `glfw` + `Vulkan` | **`cosine_text` + `glm`** |
| `src/ui/views/` | 6 个（含 2 个领域视图） | 4 个（file_browser / list_view / table / tree_view） |
| `grep 'xel::anim' src/ test/ examples/` | 217 处使用 + 14 个声明 | **0** |
| `ctest` | 87/87 | **87/87** |

### 具体改动

**P1-1 · `anim/` → `model/`**

- `git mv src/anim src/model`（15 个文件，历史保留）
- 31 处 `#include "anim/X.hpp"` → `"model/X.hpp"`
- `namespace xel::anim` → `namespace xel::model`（13 个文件，含 `} // namespace` 注释）
- 217 处 `anim::` → `model::`（editor.hpp/cpp、scene_view、timeline_view、7 个测试）
- `editor.cpp` 的 TU 内别名：`namespace xel::model { namespace scene = ::xel::scene; }`
- 序列化不受影响：`.cosine` 格式里没有 `"anim"` 字符串，只用字段名
- CMake：`cosine_anim` → `cosine_model`（target 名、7 个测试的链接项）

**P1-2 · 领域视图搬出 UI 层**

- `git mv src/ui/views/scene_view.hpp src/cosine/scene_view.hpp`（184 行）
- `git mv src/ui/views/timeline_view.hpp src/cosine/timeline_view.hpp`（548 行）
- `cosine_ui` 去掉 `PUBLIC cosine_anim`
- `test_ui_scene_view` 补链 `cosine_model`（它自己用了 `scene::Scene`，
  之前是蹭 `cosine_ui` 的传递依赖 —— 依赖图现在诚实了）

**`preview_ruler` 留在 `ui/core/`**（与文档 §1.3 的原判断相反）

文档原本建议把 `ui/core/preview_ruler.hpp` 也搬走。实际发现它**不依赖 `model`**
（是个通用标尺控件），且被 `examples/ui_demo/sections/overlay.cpp` 和
`test_ui_preview_ruler` 使用 —— 搬走会让示例和测试拖上整个 `cosine_editor`
（连带 backend/vulkan）。留在 UI 层是正确的。

**顺带完成 P3**

`cosine_ui` 的 `PRIVATE glfw` 是幽灵依赖（`grep glfw src/ui/` 只有一行注释
提到「GLFW 窗口」这个词），`Vulkan::Vulkan` 在 P0-1 之后也不再需要。
两项一并删掉，`cosine_ui` 现在只有 `cosine_text` + `glm::glm`。

**P0 遗留的 white_uv 不一致已清理**

`scene_view.hpp` / `timeline_view.hpp` 里用 `active_font_atlas()->white_uv()`
画纯色块的两处，改成 `graphics::kWhiteUv` + `TextureSlot::White`。
现在全项目的纯色图元统一走白纹理槽，可以合批。

### 剩余 P2 / P3

- **P2-1**（接口部分已完成）：`RenderBackend` 已含 `upload_texture` / `clear_texture` /
  `set_image_name` / `max_image_slots`，`cosine_editor` 只依赖接口；剩余 `wait_idle` 与工厂未做。
- **P2-2**：`Renderer` 抽 `VulkanResources` / `FontTexture` / `ImageSlots`
- **P3**：`core/`（`display_scale`、`utf8`）、`platform/`（`window`、`asset_path`、`png_writer`）
  的目录归位与 target 细分；`src/cosine/` → `src/editor/` 改名
