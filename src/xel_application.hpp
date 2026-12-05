#pragma once

#include "platform/window.hpp"
#include "backend/vulkan/vulkan_context.hpp"
#include "backend/vulkan/vulkan_resources.hpp"
#include "backend/vulkan/font_atlas_owner.hpp"
#include "backend/vulkan/pipeline_cache.hpp"
#include "backend/vulkan/surface.hpp"
#include "backend/vulkan/swap_chain.hpp"
#include "backend/vulkan/frame_loop.hpp"
#include "backend/vulkan/renderer.hpp"
#include "core/display_scale.hpp"
#include "ui/system/ui_runtime.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xel
{
using WindowHandle = std::uint32_t;
inline constexpr WindowHandle kMainWindow = 0;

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

    WindowHandle create_window(Options options);
    void close_window(WindowHandle handle);
    std::uint32_t window_count() const { return static_cast<std::uint32_t>(windows_.size()); }

    ui::UiRuntime& ui(WindowHandle handle = kMainWindow);
    const ui::UiRuntime& ui(WindowHandle handle = kMainWindow) const;
    backend::RenderBackend& gfx(WindowHandle handle = kMainWindow);
    const backend::RenderBackend& gfx(WindowHandle handle = kMainWindow) const;
    backend::vulkan::Renderer& renderer(WindowHandle handle = kMainWindow);
    backend::vulkan::SwapChain& swap_chain(WindowHandle handle = kMainWindow);
    backend::vulkan::FrameLoop& frame_loop(WindowHandle handle = kMainWindow);
    backend::Window& window(WindowHandle handle = kMainWindow);
    const backend::Window& window(WindowHandle handle = kMainWindow) const;

    const graphics::DisplayScale& display_scale(WindowHandle handle = kMainWindow) const;
    float ui_scale(WindowHandle handle = kMainWindow) const;
    void set_ui_scale(float scale);
    void set_ui_scale(WindowHandle handle, float scale);

    using FrameFn = std::function<void(float dt)>;
    int run(const FrameFn& frame = {});

    void poll_events();
    bool save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
                  WindowHandle handle = kMainWindow);

    bool quit_requested() const;
    void request_quit();
    // 关闭拦截：返回 false 则撤销本次关闭请求（未保存时先确认）。
    using CloseHandler = std::function<bool()>;
    void set_close_handler(CloseHandler handler) { close_handler_ = std::move(handler); }
    bool window_open(WindowHandle handle) const;

private:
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

    std::unique_ptr<WindowInstance> create_instance(Options options);
    void finish_instance(WindowInstance& inst);

    void apply_display_scale(WindowInstance& inst);
    void poll_events(WindowInstance& inst);
    float frame_dt(const WindowInstance& inst) const;
    void destroy_closed_windows();

    std::unique_ptr<backend::vulkan::VulkanContext> vulkan_context_;
    std::unique_ptr<backend::vulkan::VulkanResources> resources_;
    std::unique_ptr<backend::vulkan::FontAtlasOwner> fonts_;
    std::unique_ptr<backend::vulkan::PipelineCache> pipeline_cache_;

    std::vector<std::unique_ptr<WindowInstance>> windows_;
    CloseHandler close_handler_;

    float ui_scale_seed_ = 1.0f;
};
} // namespace xel
