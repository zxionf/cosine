#include "platform/window.hpp"

#include "platform/platform.hpp"

#include "platform/window_backend.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace xel::backend
{
namespace
{
std::string lower_copy(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

platform::WindowBackendPreference resolve_backend_preference()
{
    platform::WindowBackendPreference preference = platform::window_backend_preference();
    if (const char* env = std::getenv("COSINE_WINDOW_BACKEND")) {
        if (env[0] != '\0') {
            const std::string value = lower_copy(env);
            if (value == "win32" || value == "windows") {
                preference = platform::WindowBackendPreference::Win32;
            } else if (value == "glfw") {
                preference = platform::WindowBackendPreference::Glfw;
            } else if (value == "auto") {
                preference = platform::WindowBackendPreference::Auto;
            }
        }
    }
    if (preference == platform::WindowBackendPreference::Auto) {
        return platform::WindowBackendPreference::Glfw;
    }
    return preference;
}

std::unique_ptr<platform::WindowBackend> create_backend(const platform::WindowConfig& config,
                                                        platform::WindowCallbacks callbacks)
{
    const platform::WindowBackendPreference preference = resolve_backend_preference();
    if (preference == platform::WindowBackendPreference::Win32) {
#if defined(_WIN32)
        return platform::create_win32_window_backend(config, std::move(callbacks));
#else
        throw std::runtime_error("Win32 window backend is only available on Windows");
#endif
    }
    return platform::create_glfw_window_backend(config, std::move(callbacks));
}
} // namespace

Window::Window(int width, int height, std::string name, bool visible)
: width_{width}, height_{height}
{
    platform::WindowConfig config;
    config.width = width;
    config.height = height;
    config.title = std::move(name);
    config.visible = visible;
    platform::WindowCallbacks callbacks;
    callbacks.framebuffer_resized = [this](int new_width, int new_height) {
        on_framebuffer_size(new_width, new_height);
    };
    callbacks.refresh = [this] {
        if (refresh_handler_) refresh_handler_();
    };
    backend_ = create_backend(config, std::move(callbacks));
    const platform::Extent extent = backend_->framebuffer_extent();
    width_ = static_cast<int>(extent.width);
    height_ = static_cast<int>(extent.height);
}

Window::~Window() = default;

void Window::on_framebuffer_size(int width, int height)
{
    set_framebuffer_size(width, height);
}

void Window::set_framebuffer_size(int width, int height)
{
    width_ = width;
    height_ = height;
    framebuffer_resized_ = true;
    viewport_ = {static_cast<float>(width), static_cast<float>(height)};
    viewport_pending_ = width > 0 && height > 0;
}

void Window::poll()
{
    pending_events_.clear();
    backend_->poll();
    auto raw = backend_->take_events();
    pending_events_.reserve(raw.size());
    for (event::InputEvent& event : raw) {
        switch (event.type) {
            case event::InputEvent::Type::MouseMove:
            case event::InputEvent::Type::MouseButtonDown:
            case event::InputEvent::Type::MouseButtonUp:
            case event::InputEvent::Type::MouseScroll:
                event.mouse_pos = window_to_logical(event.mouse_pos);
                break;
            default:
                break;
        }
        pending_events_.push_back(std::move(event));
    }
}

glm::vec2 Window::take_viewport()
{
    viewport_pending_ = false;
    return viewport_;
}

bool Window::quit_requested() const
{
    return backend_->quit_requested();
}

void Window::request_quit()
{
    backend_->request_quit();
}

void Window::cancel_quit()
{
    backend_->cancel_quit();
}

void Window::hide()
{
    backend_->hide();
}

bool Window::key_down(event::KeyCode key) const
{
    return backend_->key_down(key);
}

void Window::set_ime_active(bool active)
{
    backend_->set_ime_active(active);
}

void Window::set_ime_cursor_area(glm::vec2 logical_pos, glm::vec2 logical_size)
{
    // 逆 window_to_logical：logical = window * (dpr / ui_scale)
    const float dpr = scale_.dpr > 0.0f ? scale_.dpr : 1.0f;
    const float factor = scale_.ui_scale / dpr;
    backend_->set_ime_cursor_area(logical_pos * factor, logical_size * factor);
}

int Window::refresh_rate_hz() const
{
    return backend_->refresh_rate_hz();
}

void Window::set_cursor(Cursor cursor)
{
    platform::Cursor platform_cursor = platform::Cursor::Arrow;
    switch (cursor) {
        case Cursor::Arrow: break;
        case Cursor::ResizeEW: platform_cursor = platform::Cursor::ResizeEW; break;
        case Cursor::ResizeNS: platform_cursor = platform::Cursor::ResizeNS; break;
        case Cursor::ResizeNWSE: platform_cursor = platform::Cursor::ResizeNWSE; break;
        case Cursor::ResizeNESW: platform_cursor = platform::Cursor::ResizeNESW; break;
    }
    backend_->set_cursor(platform_cursor);
}

void Window::set_window_size(int width, int height)
{
    backend_->resize(width, height);
}

platform::Extent Window::get_extent() const
{
    return backend_->framebuffer_extent();
}

platform::Extent Window::get_window_extent() const
{
    return backend_->window_extent();
}

vulkan::FramebufferSize Window::framebuffer_size() const
{
    const platform::Extent extent = get_extent();
    return {extent.width, extent.height};
}

bool Window::take_resize_flag()
{
    if (!framebuffer_resized_) return false;
    framebuffer_resized_ = false;
    return true;
}

VkSurfaceKHR Window::create_vulkan_surface(VkInstance instance) const
{
    return backend_->create_vulkan_surface(instance);
}

std::vector<const char*> window_instance_extensions()
{
    const platform::WindowBackendPreference preference = resolve_backend_preference();
#if defined(_WIN32)
    if (preference == platform::WindowBackendPreference::Win32) {
        return platform::win32_window_instance_extensions();
    }
#endif
    return platform::glfw_window_instance_extensions();
}

std::pair<float, float> Window::framebuffer_scale() const
{
    const platform::Extent framebuffer = get_extent();
    const platform::Extent window = get_window_extent();
    if (window.width == 0 || window.height == 0) return {1.0f, 1.0f};
    return {
        static_cast<float>(framebuffer.width) / static_cast<float>(window.width),
        static_cast<float>(framebuffer.height) / static_cast<float>(window.height),
    };
}

glm::vec2 Window::cursor_pos()
{
    return backend_->cursor_pos();
}

const char* Window::backend_name() const
{
    return backend_->name();
}
} // namespace xel::backend
