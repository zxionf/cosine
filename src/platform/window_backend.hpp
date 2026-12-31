#pragma once

#include "events/event.hpp"
#include "platform/types.hpp"

#include <vulkan/vulkan.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace xel::platform
{
struct WindowConfig
{
    int width = 1280;
    int height = 720;
    std::string title;
    bool visible = true;
};

struct WindowCallbacks
{
    std::function<void(int, int)> framebuffer_resized;
    std::function<void()> refresh;
};

// 平台窗口后端接口：GLFW / Win32 各自实现 公共头只暴露 backend::Window
class WindowBackend
{
public:
    virtual ~WindowBackend() = default;

    virtual void poll() = 0;
    // 返回窗口坐标系的原始输入事件
    virtual std::vector<event::InputEvent> take_events() = 0;
    virtual Extent framebuffer_extent() const = 0;
    virtual Extent window_extent() const = 0;
    virtual glm::vec2 cursor_pos() const = 0;
    virtual void set_cursor(Cursor cursor) = 0;
    virtual bool quit_requested() const = 0;
    virtual void request_quit() = 0;
    virtual void cancel_quit() = 0;
    virtual void hide() = 0;
    virtual bool key_down(event::KeyCode key) const = 0;
    virtual void resize(int width, int height) = 0;
    virtual VkSurfaceKHR create_vulkan_surface(VkInstance instance) const = 0;
    virtual std::vector<const char*> instance_extensions() const = 0;
    // IME：焦点文本控件激活时开启候选/组合 定位候选窗到窗口坐标系区域
    virtual void set_ime_active(bool active) = 0;
    virtual void set_ime_cursor_area(glm::vec2 pos, glm::vec2 size) = 0;
    virtual const char* name() const = 0;
    // 主显示器刷新率（Hz）：主循环帧率上限同步显示器用；无法查询时回退 60
    virtual int refresh_rate_hz() const = 0;
};

std::unique_ptr<WindowBackend> create_glfw_window_backend(const WindowConfig& config,
                                                         WindowCallbacks callbacks);
std::vector<const char*> glfw_window_instance_extensions();
std::unique_ptr<WindowBackend> create_win32_window_backend(const WindowConfig& config,
                                                          WindowCallbacks callbacks);
std::vector<const char*> win32_window_instance_extensions();
} // namespace xel::platform
