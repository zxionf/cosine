#pragma once

#include "vulkan_context.hpp"
#include "window_state.hpp"

namespace xel::backend::vulkan
{
// 交换链用的 surface + 平台窗口状态
// surface 句柄由平台创建（GLFW / vkCreateAndroidSurfaceKHR）后交给这里接管
class Surface
{
public:
    // 接管 raw handle 析构时销毁
    Surface(VulkanContext& context, vk::SurfaceKHR raw, WindowState& state);
    ~Surface() = default;

    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    Surface(Surface&&) = delete;
    Surface& operator=(Surface&&) = delete;

    vk::SurfaceKHR handle() const { return *surface_; }
    bool valid() const { return surface_ != nullptr; }

    // 当前 framebuffer 尺寸 窗口最小化时可能为 0 物理尺寸
    vk::Extent2D framebuffer_extent() const;

    WindowState& window_state() { return state_; }
    const WindowState& window_state() const { return state_; }

private:
    vk::raii::SurfaceKHR surface_ = nullptr;
    WindowState& state_;
};
} // namespace xel::backend::vulkan
