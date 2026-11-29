#pragma once

#include "backend/window.hpp"
#include "backend/vulkan/vulkan_context.hpp"
#include "backend/vulkan/vulkan_resources.hpp"
#include "backend/vulkan/font_atlas_owner.hpp"
#include "backend/vulkan/surface.hpp"
#include "backend/vulkan/swap_chain.hpp"
#include "backend/vulkan/frame_loop.hpp"
#include "backend/vulkan/renderer.hpp"
#include "graphics/display_scale.hpp"
#include "ui/system/ui_runtime.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xel
{
// 窗口句柄：不透明整数。指针会在窗口关闭后失效，整数不会静默访问已释放对象。
using WindowHandle = std::uint32_t;
inline constexpr WindowHandle kMainWindow = 0;

// ── 组合根：装配窗口 / Vulkan / UI，并提供一个标准主循环 ─────────────
//
// **多窗口**：一个 VkDevice 被所有窗口共享（`VulkanContext`），pipeline 缓存与
// 字体图集也是设备级的（`Renderer` 内部 / `FontAtlasOwner`）。每个窗口各自拥有
// surface、swapchain、帧时序、descriptor set 和 UI 树。
//
// 单窗口用法与以前完全一样：
//
//   Application app{{1280, 840, "demo"}};
//   build_ui(app.ui());
//   app.run([](float dt) { ... });
//
// 多窗口：
//
//   Application app{{640, 480, "left"}};
//   auto right = app.create_window({640, 480, "right"});
//   build_ui(app.ui());        // 主窗口
//   build_ui(app.ui(right));
//   app.run([&](float dt) { ... });   // frame 每帧只调一次（主窗口 dt）
class Application
{
public:
    struct Options
    {
        int width = 1280;
        int height = 840;
        std::string title = "xel";
    };

    explicit Application(Options options);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // ── 窗口 ──────────────────────────────────────────────────────
    // 新窗口共享已有 device / pipeline / 字体图集，只新建 per-window 资源。
    WindowHandle create_window(Options options);
    // 标记关闭：不再渲染该窗口，`run()` 结束后回收。
    void close_window(WindowHandle handle);
    std::uint32_t window_count() const { return static_cast<std::uint32_t>(windows_.size()); }

    // ── 窄接口（默认主窗口，单窗口调用点不需要改）──────────────────
    ui::UiRuntime& ui(WindowHandle handle = kMainWindow);
    const ui::UiRuntime& ui(WindowHandle handle = kMainWindow) const;
    // 渲染后端接口（examples / 测试只用它，不依赖 Vulkan）。
    backend::RenderBackend& gfx(WindowHandle handle = kMainWindow);
    const backend::RenderBackend& gfx(WindowHandle handle = kMainWindow) const;
    // Vulkan 专用面：图片槽上传、设备等待等。
    backend::vulkan::Renderer& renderer(WindowHandle handle = kMainWindow);
    backend::vulkan::SwapChain& swap_chain(WindowHandle handle = kMainWindow);
    backend::vulkan::FrameLoop& frame_loop(WindowHandle handle = kMainWindow);
    backend::Window& window(WindowHandle handle = kMainWindow);
    const backend::Window& window(WindowHandle handle = kMainWindow) const;

    // ── 显示比例 ──────────────────────────────────────────────────
    const graphics::DisplayScale& display_scale(WindowHandle handle = kMainWindow) const;
    float ui_scale(WindowHandle handle = kMainWindow) const;
    // 设置用户比例：夹取后一次性扇出（输入换算 / root 尺寸 / 渲染 / 字体）。
    // 单参版本作用于所有窗口，并且成为新窗口的初始比例。
    void set_ui_scale(float scale);
    void set_ui_scale(WindowHandle handle, float scale);

    // ── 主循环 ────────────────────────────────────────────────────
    // frame(dt) 为本帧业务逻辑（dt 秒，来自上一帧耗时，夹到 [0, 0.1]）。
    // 多窗口时每帧只调用一次（用主窗口的 dt），UI tick 对每个窗口各一次。
    // 返回进程退出码（当前恒为 0）；退出前等待 GPU 空闲。
    using FrameFn = std::function<void(float dt)>;
    int run(const FrameFn& frame = {});

    // ── 单步能力（离屏导出 / 测试）─────────────────────────────────
    void poll_events();
    bool save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
                  WindowHandle handle = kMainWindow);

    // 所有窗口都请求退出才为 true（关掉一个窗口不会结束进程）。
    bool quit_requested() const;
    void request_quit();
    // 该窗口是否还在（用户点 X 或 close_window 后变为 false）。
    bool window_open(WindowHandle handle) const;

private:
    // 每个窗口独占的资源。设备级的东西（device / pipeline / 字体）不在这里。
    struct WindowInstance
    {
        std::unique_ptr<backend::Window> window;
        std::unique_ptr<backend::vulkan::Surface> surface;
        std::unique_ptr<backend::vulkan::SwapChain> swap_chain;
        std::unique_ptr<backend::vulkan::Renderer> renderer;
        std::unique_ptr<backend::vulkan::FrameLoop> frame_loop;
        std::unique_ptr<ui::UiRuntime> ui;
        graphics::DisplayScale scale{};
        bool closed = false;
    };

    WindowInstance& instance(WindowHandle handle);
    const WindowInstance& instance(WindowHandle handle) const;
    bool valid(WindowHandle handle) const;

    // 建 window + surface；首个窗口顺带完成设备初始化。
    std::unique_ptr<WindowInstance> create_instance(Options options);
    // surface 就绪后补齐交换链/渲染器/帧时序/UI。
    void finish_instance(WindowInstance& inst);

    void apply_display_scale(WindowInstance& inst);
    void poll_events(WindowInstance& inst);
    float frame_dt(const WindowInstance& inst) const;
    void destroy_closed_windows();

    // 设备级：instance / device / queue。所有窗口共享。
    // 必须在第一个 Window 之后创建：instance 的 surface 扩展靠
    // 平台库提供的 surface 扩展列表，而它要求平台已初始化。
    std::unique_ptr<backend::vulkan::VulkanContext> vulkan_context_;
    // 设备级：资源工具（image/buffer/单次命令），多窗口共享一份。
    std::unique_ptr<backend::vulkan::VulkanResources> resources_;
    // 设备级：字体图集 16MB + FreeType face，绝不能每个窗口一份。
    std::unique_ptr<backend::vulkan::FontAtlasOwner> fonts_;

    // 每窗口一套。声明在设备级之后 → 先于它们析构。
    std::vector<std::unique_ptr<WindowInstance>> windows_;

    // 新窗口继承的 ui_scale（COSINE_UI_SCALE 或 set_ui_scale 设置）。
    float ui_scale_seed_ = 1.0f;
};
} // namespace xel
