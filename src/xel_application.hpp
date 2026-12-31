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
#include "events/event.hpp"
#include "export/audio.hpp"
#include "export/export.hpp"
#include "export/video_export.hpp"
#include "graphics/frame_buffer.hpp"
#include "ui/debug/pixel_inspector.hpp"
#include "ui/system/ui_runtime.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace xel
{
using WindowHandle = std::uint32_t;
inline constexpr WindowHandle kMainWindow = 0;

struct InspectorOverlayDrawable final : graphics::Drawable
{
    const ui::debug::PixelInspector* inspector = nullptr;

    void append_to(graphics::DrawList& list) const override;
    graphics::TextureHandle texture() const override;
};

class Application
{
public:
    struct Options
    {
        int width = 1280;
        int height = 840;
        std::string title = "xel";
        // 隐藏窗口：离屏/无交互导出入口 不依赖窗口消息循环
        bool hidden = false;
        // 内嵌像素检查器（也可由 COSINE_UI_INSPECTOR 环境变量打开）
        bool ui_inspector = false;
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
    using FrameTimeFn = std::function<void(const exporting::FrameTime&)>;
    int run(const FrameFn& update = {});
    // 带帧号/时间的更新循环：实时与离线导出都提供确定性 FrameTime
    int run_frames(const FrameTimeFn& update = {});
    std::uint32_t current_frame_index() const { return frame_index_; }

    // 实时输入观察器：在事件送入 UI 前回调 用于录制输入脚本
    using InputObserver = std::function<void(std::uint32_t, const event::InputEvent&)>;
    void set_input_observer(InputObserver observer) { input_observer_ = std::move(observer); }
    // 导出音频回调：与视频 update 共用同一帧时间轴
    void set_audio_fill(exporting::AudioFillFn fill) { audio_fill_ = std::move(fill); }

    // 一帧要画的内容（引擎持副本 / 指针）：update 回调只改状态 不直接画
    // 这样可以脱离 update 重画一帧 —— 拖动缩放时 Windows 的模态循环会阻塞主循环，
    // 只有窗口的 WM_PAINT 能拿到控制权
    void set_scene3d(const graphics::Scene3D& scene, WindowHandle handle = kMainWindow);
    void clear_scene3d(WindowHandle handle = kMainWindow);
    // 应用层 2D 内容（不拥有，调用方保证指针比窗口活得久）
    void set_overlay(const graphics::Drawable* overlay, WindowHandle handle = kMainWindow);

    void poll_events();
    // 自动重绘开关：默认 true（所有 update 都重绘，兼容示例）
    // 关闭后只在输入 / UI 布局 / 过渡动画 / request_redraw 时重绘
    void set_auto_redraw(bool enabled) { auto_redraw_ = enabled; }
    bool auto_redraw() const { return auto_redraw_; }
    void request_redraw();

    // 统一离屏捕获入口：按导出视口重新 layout UI 输出 FrameBuffer
    struct CaptureRequest
    {
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        float pixel_scale = 1.0f;
        std::optional<float> time_seconds;
        glm::vec4 clear_color{0.0f, 0.0f, 0.0f, 0.0f};
        float ui_dt = 0.0f;
        bool include_scene = true;
        bool include_overlay = true;
        bool include_ui = true;
    };

    graphics::FrameBuffer capture_frame(const CaptureRequest& request,
                                        WindowHandle handle = kMainWindow);

    using ExportUpdateFn = std::function<void(const exporting::FrameTime&)>;
    using ExportFrameFn = std::function<bool(const exporting::FrameTime&,
                                             const graphics::FrameBuffer&)>;
    // 确定性导出循环：固定 fps 与帧数 不依赖 VSync/墙钟
    bool export_frames(const exporting::ExportSpec& spec, const ExportUpdateFn& update,
                       const ExportFrameFn& on_frame, WindowHandle handle = kMainWindow);

    struct VideoExportResult
    {
        bool ok = false;
        bool used_fallback = false;
        std::string output_path;
        std::string message;
    };

    // 视频导出：独立 writer 线程 + 有界队列 + 可切换编码后端 + 可选音频回调/混流
    VideoExportResult export_video(const exporting::VideoExportConfig& config,
                                   const ExportUpdateFn& update,
                                   WindowHandle handle = kMainWindow,
                                   const exporting::AudioFillFn& audio = {});
    using ExportSinkFactory = std::function<bool(const exporting::VideoExportConfig&,
                                                 exporting::SinkSelection&, std::string&)>;
    // 测试/宿主自定义编码后端工厂 留空使用内置 create_video_sink
    void set_export_sink_factory(ExportSinkFactory factory)
    {
        export_sink_factory_ = std::move(factory);
    }

    bool save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
                  WindowHandle handle = kMainWindow);

    bool quit_requested() const;
    void request_quit();
    // 关闭拦截：返回 false 则撤销本次关闭请求（未保存时先确认）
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
        std::unique_ptr<ui::debug::PixelInspector> inspector;
        InspectorOverlayDrawable inspector_overlay;
        bool inspector_enabled = false;
        graphics::DisplayScale scale{};
        // 画什么由引擎持有：update 与绘制解耦才能从 WM_PAINT 重画
        std::optional<graphics::Scene3D> content_scene;
        const graphics::Drawable* content_overlay = nullptr;
        bool rendering = false; // 防重入：WM_PAINT 可能在帧中间被触发
        bool redraw_requested = true;
        bool closed = false;
    };

    WindowInstance& instance(WindowHandle handle);
    const WindowInstance& instance(WindowHandle handle) const;
    bool valid(WindowHandle handle) const;

    std::unique_ptr<WindowInstance> create_instance(Options options);
    void finish_instance(WindowInstance& inst);

    void apply_display_scale(WindowInstance& inst);
    void poll_events(WindowInstance& inst);
    void sync_viewport(WindowInstance& inst);
    backend::vulkan::Renderer::CaptureTicket begin_capture(const CaptureRequest& request,
                                                           WindowHandle handle);
    // 画一帧：引擎持有全部内容 不调任何用户代码；返回是否真的提交了一帧
    bool render_window(WindowInstance& inst, float dt, bool allow_skip = false);
    // WM_PAINT 入口：拖动缩放期间也能实时重画
    void refresh_window(WindowInstance& inst);
    void destroy_closed_windows();
    VideoExportResult export_video_attempt(const exporting::VideoExportConfig& config,
                                           const ExportUpdateFn& update, WindowHandle handle,
                                           const exporting::AudioFillFn& audio,
                                           std::uint32_t attempt, std::uint32_t attempts);
    void emit_export_progress(const exporting::VideoExportConfig& config,
                              const exporting::ExportProgress& progress) const;

    std::unique_ptr<backend::vulkan::VulkanContext> vulkan_context_;
    std::unique_ptr<backend::vulkan::VulkanResources> resources_;
    std::unique_ptr<backend::vulkan::FontAtlasOwner> fonts_;
    std::unique_ptr<backend::vulkan::PipelineCache> pipeline_cache_;

    std::vector<std::unique_ptr<WindowInstance>> windows_;
    CloseHandler close_handler_;
    InputObserver input_observer_;
    exporting::AudioFillFn audio_fill_;
    ExportSinkFactory export_sink_factory_;
    std::uint32_t frame_index_ = 0;
    bool auto_redraw_ = true;
    bool in_run_loop_ = false;
    double frame_period_seconds_ = 1.0 / 60.0;

    float ui_scale_seed_ = 1.0f;
};
} // namespace xel
