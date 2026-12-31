#include "xel_application.hpp"

#include "export/ffmpeg_mux.hpp"
#include "platform/png_writer.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <string_view>
#include <system_error>

namespace
{
xel::backend::Window::Cursor to_window_cursor(xel::ui::CursorShape shape)
{
    using Cursor = xel::backend::Window::Cursor;
    switch (shape) {
        case xel::ui::CursorShape::ResizeEW:   return Cursor::ResizeEW;
        case xel::ui::CursorShape::ResizeNS:   return Cursor::ResizeNS;
        case xel::ui::CursorShape::ResizeNWSE: return Cursor::ResizeNWSE;
        case xel::ui::CursorShape::ResizeNESW: return Cursor::ResizeNESW;
        case xel::ui::CursorShape::Arrow:      break;
    }
    return Cursor::Arrow;
}

float ui_scale_from_env(float dpr)
{
    const char* env = std::getenv("COSINE_UI_SCALE");
    if (env == nullptr) return 1.0f;
    const std::string_view value{env};
    if (value == "auto") return std::max(1.0f, dpr);
    return std::stof(std::string{value});
}

float exit_after_from_env()
{
    const char* env = std::getenv("COSINE_EXIT_AFTER");
    return env != nullptr ? static_cast<float>(std::atof(env)) : 0.0f;
}

bool env_flag(const char* name)
{
    const char* env = std::getenv(name);
    if (env == nullptr || env[0] == '\0') return false;
    const std::string_view value{env};
    return value != "0" && value != "false" && value != "FALSE";
}

std::string lower_extension(const std::string& path)
{
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

struct CompositeDrawable final : xel::graphics::Drawable
{
    const xel::graphics::Drawable* overlay = nullptr;
    const xel::graphics::Drawable* ui = nullptr;

    void append_to(xel::graphics::DrawList& list) const override
    {
        if (overlay != nullptr) overlay->append_to(list);
        if (ui != nullptr) ui->append_to(list);
    }

    xel::graphics::TextureHandle texture() const override
    {
        return xel::graphics::kFontTexture;
    }
};

} // namespace

namespace xel
{
void InspectorOverlayDrawable::append_to(graphics::DrawList& list) const
{
    if (inspector != nullptr) inspector->draw(list);
}

graphics::TextureHandle InspectorOverlayDrawable::texture() const
{
    return graphics::kFontTexture;
}
Application::Application(Options options)
{
    // 视频导出由确定性循环驱动 默认不显示窗口 不依赖桌面交互
    if (exporting::video_export_requested()) options.hidden = true;
    if (env_flag("COSINE_UI_INSPECTOR")) options.ui_inspector = true;
    windows_.push_back(create_instance(std::move(options)));
}

Application::~Application()
{
    if (vulkan_context_ && vulkan_context_->device_ready()) {
        vulkan_context_->device().waitIdle();
    }
}

std::unique_ptr<Application::WindowInstance> Application::create_instance(Options options)
{
    auto inst = std::make_unique<WindowInstance>();
    if (env_flag("COSINE_UI_INSPECTOR")) options.ui_inspector = true;
    inst->inspector_enabled = options.ui_inspector;

    inst->window = std::make_unique<backend::Window>(options.width, options.height, options.title,
                                                    !options.hidden);

    if (!vulkan_context_) {
        // 实例扩展由平台注入（桌面走 GLFW）
        vulkan_context_ = std::make_unique<backend::vulkan::VulkanContext>(
            backend::window_instance_extensions());
    }

    const VkSurfaceKHR raw_surface =
        inst->window->create_vulkan_surface(*vulkan_context_->instance());
    inst->surface = std::make_unique<backend::vulkan::Surface>(
        *vulkan_context_, raw_surface, *inst->window);

    if (!vulkan_context_->device_ready()) {
        vulkan_context_->initialize_device(*inst->surface);
        resources_ = std::make_unique<backend::vulkan::VulkanResources>(*vulkan_context_);
        fonts_ = std::make_unique<backend::vulkan::FontAtlasOwner>(*vulkan_context_, *resources_);
        pipeline_cache_ = std::make_unique<backend::vulkan::PipelineCache>(*vulkan_context_);
        ui_scale_seed_ = ui_scale_from_env(inst->window->framebuffer_scale().first);
    }

    finish_instance(*inst);
    return inst;
}

void Application::finish_instance(WindowInstance& inst)
{
    inst.swap_chain = std::make_unique<backend::vulkan::SwapChain>(*vulkan_context_, *inst.surface, *resources_);
    inst.renderer = std::make_unique<backend::vulkan::Renderer>(*vulkan_context_, *resources_, *fonts_,
                                                               *pipeline_cache_);
    inst.frame_loop = std::make_unique<backend::vulkan::FrameLoop>(*vulkan_context_, *inst.swap_chain);
    inst.ui = std::make_unique<ui::UiRuntime>();

    ui::UiRuntime& ui = *inst.ui;

    backend::Window* window = inst.window.get();
    backend::vulkan::Renderer* renderer = inst.renderer.get();
    ui.set_font_atlas(&fonts_->atlas());
    ui.bind_host({
        [window](ui::CursorShape shape) { window->set_cursor(to_window_cursor(shape)); },
        [renderer](float scale) { renderer->set_scale(scale); },
        [window](bool active) { window->set_ime_active(active); },
        [window](glm::vec2 pos, glm::vec2 size) {
            window->set_ime_cursor_area(pos, size);
        },
    });

    const float dpr = window->framebuffer_scale().first;
    inst.scale = graphics::DisplayScale::make(dpr, ui_scale_seed_);

    const auto extent = window->get_extent();
    ui.set_viewport({static_cast<float>(extent.width), static_cast<float>(extent.height)});
    apply_display_scale(inst);

    if (inst.inspector_enabled) {
        inst.inspector = std::make_unique<ui::debug::PixelInspector>();
        inst.inspector->set_font_atlas(inst.ui->context()->font_atlas);
        if (const char* zoom_env = std::getenv("COSINE_UI_INSPECTOR_ZOOM")) {
            const int zoom = std::atoi(zoom_env);
            if (zoom == 2 || zoom == 4 || zoom == 8 || zoom == 16) {
                inst.inspector->set_zoom(static_cast<std::uint32_t>(zoom));
            }
        }
        if (const char* mode_env = std::getenv("COSINE_UI_INSPECTOR_MODE")) {
            if (std::string_view{mode_env} == "locked") inst.inspector->set_locked_mode(true);
        }
        inst.inspector->set_active(true);
        inst.inspector_overlay.inspector = inst.inspector.get();
    }

    // WM_PAINT 入口：只能捕获对象地址（unique_ptr 里的 WindowInstance 地址稳定）
    WindowInstance* self = &inst;
    inst.window->set_refresh_handler([this, self]() { refresh_window(*self); });
}

WindowHandle Application::create_window(Options options)
{
    auto inst = create_instance(std::move(options));
    windows_.push_back(std::move(inst));
    return static_cast<WindowHandle>(windows_.size() - 1);
}

void Application::close_window(WindowHandle handle)
{
    if (!valid(handle)) return;
    WindowInstance& inst = instance(handle);
    if (inst.closed) return;
    inst.closed = true;
    inst.window->request_quit();
    inst.window->hide();
}

void Application::destroy_closed_windows()
{
    std::erase_if(windows_, [](const auto& w) { return w->closed; });
}

bool Application::valid(WindowHandle handle) const
{
    return handle < windows_.size();
}

Application::WindowInstance& Application::instance(WindowHandle handle)
{
    return *windows_[handle];
}

const Application::WindowInstance& Application::instance(WindowHandle handle) const
{
    return *windows_[handle];
}

ui::UiRuntime& Application::ui(WindowHandle handle) { return *instance(handle).ui; }
const ui::UiRuntime& Application::ui(WindowHandle handle) const { return *instance(handle).ui; }
backend::RenderBackend& Application::gfx(WindowHandle handle) { return *instance(handle).renderer; }
const backend::RenderBackend& Application::gfx(WindowHandle handle) const { return *instance(handle).renderer; }
backend::vulkan::Renderer& Application::renderer(WindowHandle handle) { return *instance(handle).renderer; }
backend::vulkan::SwapChain& Application::swap_chain(WindowHandle handle) { return *instance(handle).swap_chain; }
backend::vulkan::FrameLoop& Application::frame_loop(WindowHandle handle) { return *instance(handle).frame_loop; }
backend::Window& Application::window(WindowHandle handle) { return *instance(handle).window; }
const backend::Window& Application::window(WindowHandle handle) const { return *instance(handle).window; }

const graphics::DisplayScale& Application::display_scale(WindowHandle handle) const
{
    return instance(handle).scale;
}

float Application::ui_scale(WindowHandle handle) const
{
    return instance(handle).scale.ui_scale;
}

void Application::set_ui_scale(float scale)
{
    ui_scale_seed_ = graphics::DisplayScale::clamp_ui(scale);
    for (auto& w : windows_) {
        w->scale = w->scale.with_ui_scale(ui_scale_seed_);
        apply_display_scale(*w);
    }
}

void Application::set_ui_scale(WindowHandle handle, float scale)
{
    if (!valid(handle)) return;
    WindowInstance& inst = instance(handle);
    inst.scale = inst.scale.with_ui_scale(scale);
    apply_display_scale(inst);
}

void Application::apply_display_scale(WindowInstance& inst)
{
    inst.ui->set_display_scale(inst.scale);
    inst.window->set_display_scale(inst.scale);
}

void Application::poll_events()
{
    for (auto& w : windows_) {
        if (!w->closed) poll_events(*w);
    }
}

void Application::sync_viewport(WindowInstance& inst)
{
    if (!inst.window->has_pending_viewport()) return;
    inst.ui->set_viewport(inst.window->take_viewport());
}

void Application::poll_events(WindowInstance& inst)
{
    inst.window->poll();
    if (!inst.window->events().empty()) inst.redraw_requested = true;
    if (inst.inspector) {
        const auto extent = inst.window->get_extent();
        inst.inspector->update_surface({static_cast<float>(extent.width),
                                        static_cast<float>(extent.height)},
                                       inst.scale.ui_scale);
    }
    std::optional<event::InputEvent> pending_move;
    const auto flush_move = [&]() {
        if (!pending_move.has_value()) return;
        inst.ui->dispatch(*pending_move);
        pending_move.reset();
    };
    for (const auto& event : inst.window->events()) {
        if (inst.inspector && inst.inspector->handle_event(event)) {
            if (event.type == event::InputEvent::Type::MouseMove) pending_move.reset();
            continue;
        }
        if (input_observer_) input_observer_(frame_index_, event);
        if (event.type == event::InputEvent::Type::MouseMove) {
            pending_move = event;
            continue;
        }
        flush_move();
        inst.ui->dispatch(event);
    }
    flush_move();
    if (!inst.window->has_pending_viewport()) return;

    sync_viewport(inst);
    const float dpr = inst.window->framebuffer_scale().first;
    if (dpr > 0.0f && dpr != inst.scale.dpr) {
        inst.scale = inst.scale.with_dpr(dpr);
        apply_display_scale(inst);
    }
}

void Application::set_scene3d(const graphics::Scene3D& scene, WindowHandle handle)
{
    if (!valid(handle)) return;
    instance(handle).content_scene = scene;
    instance(handle).redraw_requested = true;
}

void Application::clear_scene3d(WindowHandle handle)
{
    if (!valid(handle)) return;
    instance(handle).content_scene.reset();
    instance(handle).redraw_requested = true;
}

void Application::set_overlay(const graphics::Drawable* overlay, WindowHandle handle)
{
    if (!valid(handle)) return;
    instance(handle).content_overlay = overlay;
    instance(handle).redraw_requested = true;
}

void Application::request_redraw()
{
    for (auto& w : windows_) w->redraw_requested = true;
}

bool Application::render_window(WindowInstance& inst, float dt, bool allow_skip)
{
    if (inst.closed || inst.rendering) return false;
    inst.rendering = true;
    struct Guard
    {
        bool& flag;
        ~Guard() { flag = false; }
    } guard{inst.rendering};

    // 窗口尺寸可能在两次 poll 之间变了（拖动缩放期间只会走 refresh 路径）
    sync_viewport(inst);

    // UI tick 只推进布局/过渡/动画 不提交 GPU；无变化时直接跳过本帧交换链
    const bool ui_activity = inst.ui->tick(dt);
    if (allow_skip && !inst.redraw_requested && !ui_activity) return false;
    inst.redraw_requested = false;

    // 尺寸变了先跟上 否则 acquire 会直接 out-of-date 白丢一帧
    if (!inst.frame_loop->ensure_current()) {
        inst.redraw_requested = true;
        return false;
    }

    backend::vulkan::FrameContext frame_ctx;
    if (!inst.frame_loop->acquire(frame_ctx)) {
        inst.redraw_requested = true;
        return false;
    }

    if (inst.inspector) {
        const auto extent = inst.window->get_extent();
        inst.inspector->update_surface({static_cast<float>(extent.width),
                                        static_cast<float>(extent.height)},
                                       inst.scale.ui_scale);
        if (inst.inspector->active()) {
            const ui::debug::InspectorVisual visual = inst.inspector->visual_for_render();
            backend::vulkan::Renderer::InspectorFrame frame{};
            frame.enabled = true;
            frame.freeze = visual.freeze;
            frame.zoom = visual.zoom;
            frame.source_x = visual.source_x;
            frame.source_y = visual.source_y;
            frame.source_width = visual.source_width;
            frame.source_height = visual.source_height;
            frame.dest_x = visual.dest_x;
            frame.dest_y = visual.dest_y;
            frame.dest_width = visual.dest_width;
            frame.dest_height = visual.dest_height;
            frame.overlay = &inst.inspector_overlay;
            inst.renderer->set_inspector_frame(frame);
        } else {
            inst.renderer->set_inspector_frame({});
        }
    } else {
        inst.renderer->set_inspector_frame({});
    }

    inst.renderer->begin_frame(frame_ctx, inst.ui->context()->theme().window_bg);
    // 绘制顺序：3D → 应用层 2D → UI（调用顺序 = 画的顺序）
    if (inst.content_scene.has_value()) inst.renderer->draw_scene3d(*inst.content_scene);
    if (inst.content_overlay != nullptr) inst.renderer->draw(*inst.content_overlay);
    inst.renderer->draw(inst.ui->root());
    inst.renderer->end_frame(frame_ctx);
    inst.frame_loop->present(frame_ctx);
    return true;
}

void Application::refresh_window(WindowInstance& inst)
{
    // 从 modal 循环里被调（WM_PAINT）：只置重绘标记 不在消息泵内嵌套 present
    if (inst.closed) return;
    inst.redraw_requested = true;
    if (in_run_loop_ || inst.rendering) return;
    render_window(inst, 0.0f, false);
}

int Application::run(const FrameFn& update)
{
    return run_frames([&](const exporting::FrameTime& time) {
        if (update) update(time.dt);
    });
}

int Application::run_frames(const FrameTimeFn& update)
{
    if (exporting::video_export_requested()) {
        exporting::VideoExportConfig config;
        std::string error;
        if (!exporting::parse_video_export_env(config, error)) {
            std::fprintf(stderr, "video export config error: %s\n", error.c_str());
            return 1;
        }
        const VideoExportResult result = export_video(config, update, kMainWindow, audio_fill_);
        if (!result.message.empty()) {
            std::fprintf(stderr, "%s\n", result.message.c_str());
        }
        if (!result.ok) return 1;
        std::printf("exported video %s\n", result.output_path.c_str());
        return 0;
    }

    const float exit_after = exit_after_from_env();
    float total_time = 0.0f;
    std::uint32_t frame_number = 0;
    int refresh_hz = 60;
    for (const auto& w : windows_) {
        if (!w->closed) {
            refresh_hz = w->window->refresh_rate_hz();
            break;
        }
    }
    frame_period_seconds_ = 1.0 / std::clamp(refresh_hz, 30, 360);
    auto last_wall = std::chrono::steady_clock::now();

    struct RunLoopGuard
    {
        bool& flag;
        ~RunLoopGuard() { flag = false; }
    } run_guard{in_run_loop_};
    in_run_loop_ = true;

    while (!quit_requested()) {
        const auto loop_start = std::chrono::steady_clock::now();
        const float dt = std::clamp(
            static_cast<float>(std::chrono::duration<double>(loop_start - last_wall).count()),
            0.0f, 0.1f);
        last_wall = loop_start;
        frame_index_ = frame_number;
        poll_events();

        bool updated = false;
        bool rendered_any = false;

        for (auto& w : windows_) {
            if (w->closed) continue;

            if (w->window->quit_requested()) {
                // 未保存确认：拒绝时撤销关闭请求 继续渲染
                if (close_handler_ && !close_handler_()) {
                    w->window->cancel_quit();
                    continue;
                }
                w->closed = true;
                w->window->hide();
                continue;
            }

            // update 每轮只调一次（主窗口 dt）；它只改状态 不负责画
            if (!updated) {
                const exporting::FrameTime time{frame_number, total_time, dt};
                if (update) update(time);
                updated = true;
            }
            if (render_window(*w, dt, !auto_redraw_)) rendered_any = true;
        }

        total_time += dt;
        ++frame_number;
        if (exit_after > 0.0f && total_time >= exit_after) request_quit();

        // 帧率上限与显示器刷新同步：即使 FIFO 被桌面合成器跳过/关闭 VSync 也不空转
        (void)rendered_any;
        if (!quit_requested()) {
            const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(frame_period_seconds_));
            std::this_thread::sleep_until(loop_start + period);
        }
    }

    if (vulkan_context_ && vulkan_context_->device_ready()) {
        vulkan_context_->device().waitIdle();
    }
    destroy_closed_windows();
    return 0;
}

bool Application::quit_requested() const
{
    if (windows_.empty()) return true;
    return std::all_of(windows_.begin(), windows_.end(),
                       [](const auto& w) { return w->closed || w->window->quit_requested(); });
}

void Application::request_quit()
{
    for (auto& w : windows_) {
        if (!w->closed) w->window->request_quit();
    }
}

bool Application::window_open(WindowHandle handle) const
{
    if (!valid(handle)) return false;
    const WindowInstance& inst = instance(handle);
    return !inst.closed && !inst.window->quit_requested();
}

backend::vulkan::Renderer::CaptureTicket Application::begin_capture(const CaptureRequest& request,
                                                                    WindowHandle handle)
{
    if (!valid(handle) || request.width == 0 || request.height == 0) return {};
    WindowInstance& inst = instance(handle);
    const float pixel_scale = request.pixel_scale > 0.0f ? request.pixel_scale : 1.0f;
    const glm::vec2 logical{
        static_cast<float>(request.width) / pixel_scale,
        static_cast<float>(request.height) / pixel_scale};

    auto& root = inst.ui->root();
    const glm::vec2 old_pos = root.bounds().pos;
    const glm::vec2 old_size = root.bounds().size;
    if (request.include_ui) {
        inst.ui->tick_at_size(logical, request.ui_dt);
    }

    CompositeDrawable composite;
    if (request.include_overlay) composite.overlay = inst.content_overlay;
    if (request.include_ui) composite.ui = &root;
    if (composite.overlay == &root) composite.overlay = nullptr;

    const graphics::Scene3D* scene = nullptr;
    if (request.include_scene && inst.content_scene.has_value()) scene = &*inst.content_scene;

    backend::CaptureOptions options;
    options.width = request.width;
    options.height = request.height;
    options.pixel_scale = pixel_scale;
    options.clear_color = request.clear_color;
    options.time_seconds = request.time_seconds;

    const auto ticket = inst.renderer->begin_capture_frame(&composite, scene, options);

    // begin_capture_frame 已同步录制完 DrawList 这里立即恢复窗口布局
    if (request.include_ui) {
        root.set_pos(old_pos);
        root.set_size(old_size);
        root.mark_layout_dirty();
        root.layout();
        root.clear_layout_dirty();
    }
    return ticket;
}

graphics::FrameBuffer Application::capture_frame(const CaptureRequest& request,
                                                WindowHandle handle)
{
    const auto ticket = begin_capture(request, handle);
    if (!ticket.valid()) return {};
    graphics::FrameBuffer frame;
    if (!instance(handle).renderer->finish_capture_frame(ticket, frame)) return {};
    return frame;
}

bool Application::export_frames(const exporting::ExportSpec& spec, const ExportUpdateFn& update,
                                const ExportFrameFn& on_frame, WindowHandle handle)
{
    if (!valid(handle) || spec.width == 0 || spec.height == 0 || spec.frame_count == 0 ||
        !(spec.fps > 0.0f)) {
        return false;
    }
    WindowInstance& inst = instance(handle);
    const float dt = 1.0f / spec.fps;
    CaptureRequest request;
    request.width = spec.width;
    request.height = spec.height;
    request.pixel_scale = spec.pixel_scale > 0.0f ? spec.pixel_scale : 1.0f;
    request.clear_color = spec.clear_color;

    if (!spec.async_readback) {
        for (std::uint32_t i = 0; i < spec.frame_count; ++i) {
            const exporting::FrameTime time{i, static_cast<float>(i) / spec.fps, dt};
            if (update) update(time);
            request.ui_dt = dt;
            request.time_seconds = time.time;
            graphics::FrameBuffer frame = capture_frame(request, handle);
            if (!frame.valid()) return false;
            if (on_frame && !on_frame(time, frame)) return false;
        }
        return true;
    }

    // 双 staging 管线：先提交下一帧 GPU 再读回上一帧 CPU 避免大分辨率串行等待
    backend::vulkan::Renderer::CaptureTicket previous_ticket{};
    exporting::FrameTime previous_time{};
    bool has_previous = false;
    auto drain_previous = [&]() {
        if (!has_previous) return true;
        graphics::FrameBuffer frame;
        const bool ok = inst.renderer->finish_capture_frame(previous_ticket, frame);
        has_previous = false;
        if (!ok) return false;
        return !on_frame || on_frame(previous_time, frame);
    };

    for (std::uint32_t i = 0; i < spec.frame_count; ++i) {
        const exporting::FrameTime time{i, static_cast<float>(i) / spec.fps, dt};
        if (update) update(time);
        request.ui_dt = dt;
        request.time_seconds = time.time;
        const auto ticket = begin_capture(request, handle);
        if (!ticket.valid()) {
            drain_previous();
            return false;
        }
        if (has_previous) {
            graphics::FrameBuffer frame;
            const bool finished = inst.renderer->finish_capture_frame(previous_ticket, frame);
            if (!finished) {
                graphics::FrameBuffer discard;
                inst.renderer->finish_capture_frame(ticket, discard);
                return false;
            }
            if (on_frame && !on_frame(previous_time, frame)) {
                graphics::FrameBuffer discard;
                inst.renderer->finish_capture_frame(ticket, discard);
                return false;
            }
        }
        previous_ticket = ticket;
        previous_time = time;
        has_previous = true;
    }

    if (!drain_previous()) return false;
    return true;
}

void Application::emit_export_progress(const exporting::VideoExportConfig& config,
                                       const exporting::ExportProgress& progress) const
{
    if (!config.progress) return;
    try {
        config.progress(progress);
    } catch (...) {
    }
}

Application::VideoExportResult Application::export_video(
    const exporting::VideoExportConfig& config, const ExportUpdateFn& update,
    WindowHandle handle, const exporting::AudioFillFn& audio)
{
    const std::uint32_t attempts = std::clamp(config.max_attempts, 1u, 8u);
    VideoExportResult last;
    for (std::uint32_t attempt = 1; attempt <= attempts; ++attempt) {
        if (exporting::export_cancel_requested(config.cancel_token)) {
            last.ok = false;
            last.message = "export canceled";
            return last;
        }
        last = export_video_attempt(config, update, handle, audio, attempt, attempts);
        if (last.ok) {
            if (attempts > 1) {
                if (!last.message.empty()) last.message += "; ";
                last.message += "attempts: " + std::to_string(attempt);
            }
            return last;
        }
        if (attempt >= attempts ||
            last.message.find("canceled") != std::string::npos ||
            last.message.find("invalid") != std::string::npos) {
            return last;
        }
    }
    return last;
}

Application::VideoExportResult Application::export_video_attempt(
    const exporting::VideoExportConfig& config, const ExportUpdateFn& update,
    WindowHandle handle, const exporting::AudioFillFn& audio, std::uint32_t attempt,
    std::uint32_t attempts)
{
    VideoExportResult result;
    if (!valid(handle) || config.spec.width == 0 || config.spec.height == 0 ||
        !(config.spec.fps > 0.0f) || config.spec.frame_count == 0) {
        result.message = "invalid video export config";
        return result;
    }
    if (static_cast<std::uint64_t>(config.start_frame) + config.spec.frame_count >
        0xFFFFFFFFull) {
        result.message = "invalid frame range";
        return result;
    }
    const auto start_clock = std::chrono::steady_clock::now();
    const auto elapsed_seconds = [&]() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_clock)
            .count();
    };
    const exporting::AudioFillFn effective_audio = audio ? audio : audio_fill_;
    exporting::AudioTimeline audio_timeline(config.audio.format, config.spec.fps);
    exporting::AudioBuffer audio_buffer;
    std::uint64_t audio_base_sample = 0;
    std::string audio_path = config.audio.output_path;
    if (config.audio.enabled) {
        if (!audio_timeline.valid()) {
            result.message = "invalid audio format or fps";
            return result;
        }
        if (audio_path.empty()) {
            std::filesystem::path derived(config.output_path);
            const char* extension =
                config.audio.container == exporting::AudioContainer::Pcm16 ? ".pcm" : ".wav";
            if (derived.has_extension()) derived.replace_extension(extension);
            else derived += extension;
            audio_path = derived.string();
        }
        if (audio_path == config.output_path) {
            result.message = "audio output path must differ from video output path";
            return result;
        }
        audio_base_sample = audio_timeline.sample_at_frame(config.start_frame);
        const std::uint64_t audio_end_sample = audio_timeline.sample_at_frame(
            config.start_frame + config.spec.frame_count);
        const std::uint64_t total =
            audio_end_sample > audio_base_sample ? audio_end_sample - audio_base_sample : 0;
        std::string alloc_error;
        if (!exporting::allocate_audio_buffer(config.audio.format, total, audio_buffer,
                                             alloc_error)) {
            result.message = alloc_error;
            return result;
        }
    }

    const std::string executable = exporting::find_ffmpeg_executable(config.ffmpeg_path);
    const bool mux_backend = config.backend == exporting::EncoderBackend::Auto ||
                             config.backend == exporting::EncoderBackend::Ffmpeg ||
                             config.backend == exporting::EncoderBackend::MediaFoundation;
    const bool mux_possible = config.audio.enabled && mux_backend && !executable.empty() &&
                              lower_extension(config.output_path) != ".raw";
    exporting::VideoExportConfig sink_config = config;
    if (mux_possible) {
        const std::filesystem::path final_path(config.output_path);
        std::string stem = final_path.stem().string();
        if (stem.empty()) stem = "video";
        const std::filesystem::path temp_path =
            final_path.parent_path() / (stem + ".video_tmp" + final_path.extension().string());
        sink_config.output_path = temp_path.string();
    }

    exporting::SinkSelection selection;
    std::string error;
    const bool sink_ok = export_sink_factory_
                             ? export_sink_factory_(sink_config, selection, error)
                             : exporting::create_video_sink(sink_config, selection, error);
    if (!sink_ok) {
        result.message = error;
        return result;
    }
    result.used_fallback = selection.used_fallback;
    result.output_path = selection.actual_output_path;
    const std::string warning = selection.message;
    const auto combine_message = [&](const std::string& suffix) {
        if (warning.empty()) return suffix;
        if (suffix.empty()) return warning;
        return warning + "; " + suffix;
    };

    exporting::VideoMetadata metadata;
    metadata.width = config.spec.width;
    metadata.height = config.spec.height;
    metadata.fps = config.spec.fps;
    metadata.frame_count = config.spec.frame_count;
    metadata.premultiplied_alpha = true;

    exporting::ExportInterruptGuard interrupt_guard;
    exporting::AsyncSinkWriter writer(*selection.sink, config.queue_capacity);
    std::uint32_t resumed_frames = 0;
    const auto emit_progress = [&](exporting::ExportStage stage, std::uint32_t completed) {
        exporting::ExportProgress progress;
        progress.stage = stage;
        progress.frames_total = config.spec.frame_count;
        progress.frames_completed = completed;
        progress.frames_written = resumed_frames + writer.frames_written();
        progress.resumed_frames = resumed_frames;
        progress.attempt = attempt;
        progress.attempts = attempts;
        progress.elapsed_seconds = elapsed_seconds();
        emit_export_progress(config, progress);
    };
    emit_progress(exporting::ExportStage::Rendering, 0);
    if (!writer.start(metadata)) {
        result.ok = false;
        result.message = combine_message(writer.error());
        return result;
    }
    resumed_frames = std::min(selection.sink->resume_frame_index(), config.spec.frame_count);

    const float dt = 1.0f / config.spec.fps;
    const std::uint32_t channels = config.audio.format.channels;
    bool canceled = false;
    std::string loop_error;
    for (std::uint32_t i = 0; i < config.spec.frame_count; ++i) {
        if (exporting::export_interrupted() ||
            exporting::export_cancel_requested(config.cancel_token)) {
            canceled = true;
            break;
        }
        const std::uint32_t frame_index = config.start_frame + i;
        const exporting::FrameTime time{frame_index,
                                        static_cast<float>(frame_index) / config.spec.fps,
                                        dt};
        if (update) update(time);
        if (exporting::export_interrupted() ||
            exporting::export_cancel_requested(config.cancel_token)) {
            canceled = true;
            break;
        }
        if (config.audio.enabled) {
            const exporting::AudioFrameTime at =
                audio_timeline.frame_at(frame_index, time.time, dt);
            if (at.sample_count > 0) {
                const std::uint64_t relative =
                    at.sample_start >= audio_base_sample
                        ? at.sample_start - audio_base_sample
                        : 0;
                if (relative + at.sample_count > audio_buffer.sample_frames()) {
                    loop_error = "audio timeline range overflow";
                    break;
                }
                std::int16_t* dst =
                    audio_buffer.samples.data() + relative * channels;
                std::fill_n(dst, static_cast<std::size_t>(at.sample_count) * channels,
                            std::int16_t{0});
                if (effective_audio) {
                    try {
                        effective_audio(at, dst);
                    } catch (const std::exception& e) {
                        loop_error = std::string("audio fill callback failed: ") + e.what();
                        break;
                    }
                }
            }
        }
        if (i < resumed_frames) {
            emit_progress(exporting::ExportStage::Rendering, i + 1);
            continue;
        }

        CaptureRequest request;
        request.width = config.spec.width;
        request.height = config.spec.height;
        request.pixel_scale = config.spec.pixel_scale > 0.0f ? config.spec.pixel_scale : 1.0f;
        request.clear_color = config.spec.clear_color;
        request.ui_dt = dt;
        request.time_seconds = time.time;
        graphics::FrameBuffer frame = capture_frame(request, handle);
        if (!frame.valid()) {
            loop_error = "offscreen capture failed at frame " + std::to_string(i);
            break;
        }
        exporting::apply_alpha_mode(frame, config.color, selection.sink->supports_alpha());
        if (!writer.submit(std::move(frame))) {
            loop_error = writer.error();
            if (loop_error.empty()) loop_error = "sink writer rejected frame";
            break;
        }
        emit_progress(exporting::ExportStage::Rendering, i + 1);
    }

    if (canceled || !loop_error.empty()) {
        if (loop_error.empty()) loop_error = writer.error();
        writer.cancel();
        result.ok = false;
        result.message = combine_message(canceled ? "export canceled" : loop_error);
        return result;
    }

    emit_progress(exporting::ExportStage::Finalizing, config.spec.frame_count);
    std::string audio_error;
    if (config.audio.enabled &&
        !exporting::write_audio_file(audio_path, audio_buffer, config.audio.container,
                                     audio_error)) {
        writer.cancel();
        result.ok = false;
        result.message = combine_message(audio_error);
        return result;
    }
    if (!writer.finish()) {
        if (config.audio.enabled) {
            std::error_code ec;
            std::filesystem::remove(audio_path, ec);
        }
        result.ok = false;
        result.message = combine_message(writer.error());
        return result;
    }

    if (config.audio.enabled && mux_possible) {
        exporting::FfmpegMuxOptions mux;
        mux.executable = executable;
        mux.audio_bitrate_kbps = config.audio.bitrate_kbps;
        mux.metadata = config.metadata;
        std::string mux_error;
        if (!exporting::mux_audio_video(mux, selection.actual_output_path, audio_path,
                                        config.output_path, mux_error)) {
            std::error_code ec;
            std::filesystem::remove(selection.actual_output_path, ec);
            std::filesystem::remove(audio_path, ec);
            result.ok = false;
            result.message = combine_message(mux_error);
            return result;
        }
        std::error_code ec;
        std::filesystem::remove(selection.actual_output_path, ec);
        result.output_path = config.output_path;
        result.used_fallback = false;
        result.ok = true;
        result.message = combine_message("muxed audio: " + audio_path);
        emit_progress(exporting::ExportStage::Completed, config.spec.frame_count);
        return result;
    }

    result.ok = true;
    std::string message = config.audio.enabled ? combine_message("audio: " + audio_path) : warning;
    if (resumed_frames > 0) {
        if (!message.empty()) message += "; ";
        message += "resumed from frame " + std::to_string(resumed_frames);
    }
    result.message = message;
    emit_progress(exporting::ExportStage::Completed, config.spec.frame_count);
    return result;
}

bool Application::save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
                           WindowHandle handle)
{
    if (!valid(handle)) return false;
    WindowInstance& inst = instance(handle);
    CaptureRequest request;
    request.width = width;
    request.height = height;
    request.pixel_scale = 1.0f;
    request.clear_color = inst.ui->context()->theme().window_bg;
    const graphics::FrameBuffer frame = capture_frame(request, handle);
    return frame.valid() && backend::write_png(path, frame);
}
} // namespace xel
