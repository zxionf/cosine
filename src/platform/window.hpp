#pragma once

#include "platform/types.hpp"
#include "events/event_source.hpp"
#include "core/display_scale.hpp"
#include "backend/vulkan/window_state.hpp"

#include <vulkan/vulkan.h>

#include <glm/glm.hpp>

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace xel::platform
{
class WindowBackend;
}

namespace xel::backend
{
// 平台窗口实例扩展（桌面 GLFW / 可选 Win32）
// 注入给 VulkanContext 后端不自己调平台 API
std::vector<const char*> window_instance_extensions();

class Window final : public event::EventSource, public vulkan::WindowState
{
public:
    Window(int width, int height, std::string name, bool visible = true);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    platform::Extent get_extent() const;
    platform::Extent get_window_extent() const;
    std::pair<float, float> framebuffer_scale() const;
    const char* backend_name() const;

    // 用已经建好的实例创建窗口 surface 返回值交给 backend::vulkan::Surface 接管
    VkSurfaceKHR create_vulkan_surface(VkInstance instance) const;

    // WindowState（后端出帧只靠这三个）
    vulkan::FramebufferSize framebuffer_size() const override;
    bool take_resize_flag() override;

    bool was_window_resized() const { return framebuffer_resized_; }
    void reset_window_resized_flag() { framebuffer_resized_ = false; }

    void set_display_scale(const graphics::DisplayScale& scale) { scale_ = scale; }
    const graphics::DisplayScale& display_scale() const { return scale_; }

    glm::vec2 window_to_logical(glm::vec2 window_pos) const
    {
        return scale_.window_to_logical(window_pos);
    }
    glm::vec2 cursor_pos();

    void poll() override;
    std::span<const event::InputEvent> events() const override { return pending_events_; }
    bool has_pending_viewport() const override { return viewport_pending_; }
    glm::vec2 take_viewport() override;
    bool quit_requested() const override;
    void request_quit() override;
    // 取消关闭请求（应用层在关闭确认被拒时调用）
    void cancel_quit();
    void hide();
    bool key_down(event::KeyCode key) const override;
    // IME 接口：逻辑 UI 坐标 -> 窗口坐标后交给平台后端
    void set_ime_active(bool active);
    void set_ime_cursor_area(glm::vec2 logical_pos, glm::vec2 logical_size);
    int refresh_rate_hz() const;

    // 窗口内容需要重画（WM_PAINT）时触发
    using RefreshHandler = std::function<void()>;
    void set_refresh_handler(RefreshHandler handler) { refresh_handler_ = std::move(handler); }

    using Cursor = platform::Cursor;
    void set_cursor(Cursor cursor);

    // 抽象窗口缩放入口：测试和多后端共用 不再暴露 GLFW 句柄
    void set_window_size(int width, int height);
    void set_framebuffer_size(int width, int height);

private:
    void on_framebuffer_size(int width, int height);

    int width_ = 0;
    int height_ = 0;
    bool framebuffer_resized_ = false;
    RefreshHandler refresh_handler_;
    graphics::DisplayScale scale_{};
    std::unique_ptr<platform::WindowBackend> backend_;

    std::vector<event::InputEvent> pending_events_;
    bool viewport_pending_ = false;
    glm::vec2 viewport_{0.0f, 0.0f};
};
} // namespace xel::backend
