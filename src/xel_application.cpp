#include "xel_application.hpp"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace
{
// UI 光标概念 → 平台窗口光标（唯一的映射点，backend 不认识 ui）。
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

// COSINE_UI_SCALE：auto 跟随真实 DPR，或指定倍数；未设置时为 1.0。
float ui_scale_from_env(float dpr)
{
    const char* env = std::getenv("COSINE_UI_SCALE");
    if (env == nullptr) return 1.0f;
    const std::string_view value{env};
    if (value == "auto") return std::max(1.0f, dpr);
    return std::stof(std::string{value});
}

// 冒烟/导出用的到时退出（秒）；0 表示不启用。
float exit_after_from_env()
{
    const char* env = std::getenv("COSINE_EXIT_AFTER");
    return env != nullptr ? static_cast<float>(std::atof(env)) : 0.0f;
}
} // namespace

namespace xel
{
Application::Application(Options options)
{
    // 顺序很重要：
    //   1. Window（平台初始化）—— instance 的 surface 扩展靠它
    //   2. VulkanContext（instance）
    //   3. Surface（用 instance 创）—— device 靠它探出 present 队列族
    //   4. resources / fonts（设备级）
    //   5. swapchain / renderer / frameloop / ui（per-window）
    windows_.push_back(create_instance(std::move(options)));
}

Application::~Application() = default;

// ── 窗口生命周期 ──────────────────────────────────────────────────

std::unique_ptr<Application::WindowInstance> Application::create_instance(Options options)
{
    auto inst = std::make_unique<WindowInstance>();

    // 1. 窗口（平台库在这里初始化）
    inst->window = std::make_unique<backend::Window>(options.width, options.height, options.title);

    // 2. instance：只在第一个窗口时创建（surface 扩展需要平台已初始化）
    if (!vulkan_context_) {
        vulkan_context_ = std::make_unique<backend::vulkan::VulkanContext>();
    }

    // 3. 本窗口的 surface
    inst->surface = std::make_unique<backend::vulkan::Surface>(*vulkan_context_, *inst->window);

    // 4. 首个窗口负责把设备拉起来（device 要用 surface 才能探出队列族）
    if (!vulkan_context_->device_ready()) {
        vulkan_context_->initialize_device(*inst->surface);
        resources_ = std::make_unique<backend::vulkan::VulkanResources>(*vulkan_context_);
        fonts_ = std::make_unique<backend::vulkan::FontAtlasOwner>(*vulkan_context_, *resources_);
        ui_scale_seed_ = ui_scale_from_env(inst->window->framebuffer_scale().first);
    }

    // 5. 交换链 / 渲染器 / 帧时序 / UI
    finish_instance(*inst);
    return inst;
}

void Application::finish_instance(WindowInstance& inst)
{
    inst.swap_chain = std::make_unique<backend::vulkan::SwapChain>(*vulkan_context_, *inst.surface);
    inst.renderer = std::make_unique<backend::vulkan::Renderer>(*vulkan_context_, *resources_, *fonts_);
    inst.frame_loop = std::make_unique<backend::vulkan::FrameLoop>(*vulkan_context_, *inst.swap_chain);
    inst.ui = std::make_unique<ui::UiRuntime>();

    ui::UiRuntime& ui = *inst.ui;

    // 宿主能力注入：字体图集（设备级共享）、系统光标、渲染缩放。
    // 注意**按值捕获指针**：局部引用变量在函数返回后悬空，lambda 会被
    // UiRuntime 长期持有，后续调用回调时会读到失效的栈帧。
    backend::Window* window = inst.window.get();
    backend::vulkan::Renderer* renderer = inst.renderer.get();
    ui.set_font_atlas(&fonts_->atlas());
    ui.bind_host({
        [window](ui::CursorShape shape) { window->set_cursor(to_window_cursor(shape)); },
        [renderer](float scale) { renderer->set_scale(scale); },
    });

    // 显示比例的**唯一事实**：dpr 来自窗口，ui_scale 来自种子（环境或用户设置）。
    const float dpr = window->framebuffer_scale().first;
    inst.scale = graphics::DisplayScale::make(dpr, ui_scale_seed_);

    const auto extent = window->get_extent();
    ui.set_viewport({static_cast<float>(extent.width), static_cast<float>(extent.height)});
    apply_display_scale(inst);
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
    // 与用户点 X 走同一条路径：标 closed（本帧起不再渲染 / 派发事件）
    // + hide（窗口从屏幕移除，但句柄与 UI 树保留到 run() 结束）。
    inst.closed = true;
    inst.window->request_quit();
    inst.window->hide();
}

void Application::destroy_closed_windows()
{
    // 句柄是下标，回收会打乱编号 —— 只在 run() 结束时统一清理，
    // 运行期间用 `closed` 标记跳过渲染。
    std::erase_if(windows_, [](const auto& w) { return w->closed; });
}

// ── 访问器 ────────────────────────────────────────────────────────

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

// ── 显示比例 ──────────────────────────────────────────────────────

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
    // 一份显示比例，两处下发：UI 运行时（root 尺寸 + 渲染/字体）、输入翻译。
    inst.ui->set_display_scale(inst.scale);
    inst.window->set_display_scale(inst.scale);
}

// ── 事件与帧 ──────────────────────────────────────────────────────

void Application::poll_events()
{
    for (auto& w : windows_) {
        if (!w->closed) poll_events(*w);
    }
}

void Application::poll_events(WindowInstance& inst)
{
    inst.window->poll();
    for (const auto& event : inst.window->events()) inst.ui->dispatch(event);
    if (!inst.window->has_pending_viewport()) return;

    inst.ui->set_viewport(inst.window->take_viewport());
    // 跨屏移动/系统缩放下 dpr 会变：视图变化时重取一次，仍只在这一处更新。
    const float dpr = inst.window->framebuffer_scale().first;
    if (dpr > 0.0f && dpr != inst.scale.dpr) {
        inst.scale = inst.scale.with_dpr(dpr);
        apply_display_scale(inst);
    }
}

float Application::frame_dt(const WindowInstance& inst) const
{
    const float seconds = static_cast<float>(inst.renderer->frame_stats().frame_time_ms) / 1000.0f;
    return std::clamp(seconds, 0.0f, 0.1f);
}

int Application::run(const FrameFn& frame)
{
    const float exit_after = exit_after_from_env();
    float total_time = 0.0f;

    while (!quit_requested()) {
        poll_events();

        // frame(dt) 是全局业务逻辑，每帧只调一次；UI tick 每窗口各一次。
        bool frame_called = false;
        float frame_dt_seconds = 0.0f;

        for (auto& w : windows_) {
            if (w->closed) continue;

            // 用户点了窗口的关闭按钮（WM_CLOSE）：只影响这一个窗口。
            // GLFW 的 should-close 只是一个标志 —— 它不隐藏窗口、不销毁窗口，
            // 也不阻止继续渲染。必须在这里显式翻译成 closed + hide，否则：
            //   · 该窗口会继续渲染（看起来“关不掉”）
            //   · 但它已被 quit_requested() 计入退出，下一个窗口一关就整进程结束
            if (w->window->quit_requested()) {
                w->closed = true;
                w->window->hide();
                continue;
            }

            // 帧时序：acquire → 业务 → UI → 录制提交 → present。
            // 窗口最小化 / 交换链过期时 acquire 返回 false，本帧跳过。
            backend::vulkan::FrameContext frame_ctx;
            if (!w->frame_loop->acquire(frame_ctx)) continue;

            // begin_frame 会更新 frame_stats，所以 dt 在 render 之前取。
            w->renderer->begin_frame(frame_ctx, w->ui->context()->theme().window_bg);
            const float dt = frame_dt(*w);

            if (!frame_called) {
                frame_dt_seconds = dt;
                if (frame) frame(dt);
                frame_called = true;
            }
            w->ui->tick(dt);

            w->renderer->draw(w->ui->root());
            w->renderer->end_frame(frame_ctx);
            w->frame_loop->present(frame_ctx);
        }

        total_time += frame_dt_seconds;
        if (exit_after > 0.0f && total_time >= exit_after) request_quit();
    }

    destroy_closed_windows();
    if (vulkan_context_ && vulkan_context_->device_ready()) {
        vulkan_context_->device().waitIdle();
    }
    return 0;
}

bool Application::quit_requested() const
{
    // 所有窗口都请求退出才算结束；关掉其中一个不影响其他窗口。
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

bool Application::save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
                           WindowHandle handle)
{
    if (!valid(handle)) return false;
    WindowInstance& inst = instance(handle);

    // 导出尺寸与窗口 DPI 无关：root 与离屏目标使用同一逻辑尺寸。
    auto& root = inst.ui->root();
    root.set_size({static_cast<float>(width), static_cast<float>(height)});
    root.mark_layout_dirty();
    root.layout();
    root.clear_layout_dirty();

    const auto pixels = inst.renderer->capture(root, width, height);
    return backend::write_png(path, width, height, pixels);
}
} // namespace xel
