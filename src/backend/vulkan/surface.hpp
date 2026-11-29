#pragma once

// ── 每窗口的 VkSurfaceKHR ─────────────────────────────────────────
//
// 多窗口的关键：`VulkanContext` 只管 instance / device / queue，**不持有 surface**。
// surface 绑定在一个 GLFW 窗口上，所以它的自然归属是「窗口实例」而不是「设备」。
//
// 创建顺序（`VulkanContext` 必须先存在，因为 surface 要从 instance 创建）：
//
//   VulkanContext context;              // instance + debug messenger
//   Window window{...};
//   Surface surface{context, window};   // 用 instance 建 surface
//   context.initialize_device(surface); // 用第一个 surface 探出 present 队列族
//
// 之后每个新窗口只需要 `Surface` + `SwapChain`，device 是共享的。

#include "vulkan_context.hpp"

#include "../window.hpp"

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

    // 当前 framebuffer 尺寸（物理像素）。窗口最小化时可能为 0。
    vk::Extent2D framebuffer_extent() const;

    // SwapChain 重建时需要等窗口恢复成非零尺寸；这里把「等待 + 退出检查」收在一处。
    // 返回 false 表示窗口已请求退出（调用方应放弃重建）。
    bool wait_for_nonzero_extent(vk::Extent2D& out_extent) const;

    Window& window() { return window_; }
    const Window& window() const { return window_; }

private:
    vk::raii::SurfaceKHR surface_ = nullptr;
    Window& window_;
};
} // namespace xel::backend::vulkan
