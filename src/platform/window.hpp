#pragma once

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "events/event_source.hpp"
#include "core/display_scale.hpp"
#include "backend/vulkan/window_state.hpp"

#include <glm/glm.hpp>

#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xel::backend
{
// GLFW 要求的实例扩展（VK_KHR_surface + 平台 surface 扩展）
// 注入给 VulkanContext 后端不自己调 GLFW
std::vector<const char*> window_instance_extensions();

class Window final : public event::EventSource, public vulkan::WindowState
{
public:
    Window(int width, int height, std::string name, bool visible = true);
    ~Window();

    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    VkExtent2D get_extent() const;
    VkExtent2D get_window_extent() const;
    std::pair<float, float> framebuffer_scale() const;

    // 用已经建好的实例创建窗口 surface 返回值交给 backend::vulkan::Surface 接管
    VkSurfaceKHR create_vulkan_surface(VkInstance instance) const;

    // WindowState（后端出帧只靠这三个）
    vulkan::FramebufferSize framebuffer_size() const override;
    bool take_resize_flag() override;

    bool was_window_resized() const { return framebuffer_resized_; }
    void reset_window_resized_flag() { framebuffer_resized_ = false; }
    GLFWwindow* get_glfw_window() { return window_; }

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

    // 窗口内容需要重画（WM_PAINT）时触发
    // Windows 拖动边框缩放时 DefWindowProc 会进入自己的模态循环 主循环拿不回控制权，
    // 只有这个回调能在拖动期间被调到 —— 实时缩放的唯一入口
    using RefreshHandler = std::function<void()>;
    void set_refresh_handler(RefreshHandler handler) { refresh_handler_ = std::move(handler); }

    enum class Cursor
    {
        Arrow,
        ResizeEW,     // 左右
        ResizeNS,     // 上下
        ResizeNWSE,   // 左上 ↔ 右下
        ResizeNESW,   // 右上 ↔ 左下
    };
    void set_cursor(Cursor cursor);

    void set_framebuffer_size(int width, int height);

private:
    void init_window(bool visible);
    void init_callbacks();
    static Window* from_glfw(GLFWwindow* window);

    void on_framebuffer_size(int width, int height);
    void on_mouse_button(int button, int action, int mods);
    void on_key(int key, int action, int mods);
    void on_char(unsigned int codepoint);
    void on_cursor_pos(double mx, double my);
    void on_scroll(double xoffset, double yoffset);

    int width_;
    int height_;
    bool framebuffer_resized_ = false;
    RefreshHandler refresh_handler_;
    graphics::DisplayScale scale_{};

    std::string window_name_;
    GLFWwindow* window_ = nullptr;
    std::unordered_map<int, GLFWcursor*> cursor_cache_;

    std::vector<event::InputEvent> pending_events_;
    bool viewport_pending_ = false;
    glm::vec2 viewport_{0.0f, 0.0f};
};
} // namespace xel::backend
