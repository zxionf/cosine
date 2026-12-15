#pragma once

#include "vulkan_context.hpp"
#include "platform/window.hpp"

namespace xel::backend::vulkan
{
class Surface
{
public:
    Surface(VulkanContext& context, Window& window);
    ~Surface() = default;

    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    Surface(Surface&&) = delete;
    Surface& operator=(Surface&&) = delete;

    vk::SurfaceKHR handle() const { return *surface_; }
    bool valid() const { return surface_ != nullptr; }

    // 当前 framebuffer 尺寸 窗口最小化时可能为 0 物理尺寸
    vk::Extent2D framebuffer_extent() const;

    Window& window() { return window_; }
    const Window& window() const { return window_; }

private:
    vk::raii::SurfaceKHR surface_ = nullptr;
    Window& window_;
};
} // namespace xel::backend::vulkan
