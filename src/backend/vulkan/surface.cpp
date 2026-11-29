#include "surface.hpp"

#include <stdexcept>

namespace xel::backend::vulkan
{
Surface::Surface(VulkanContext& context, Window& window)
: window_{window}
{
    VkSurfaceKHR raw = VK_NULL_HANDLE;
    if (glfwCreateWindowSurface(*context.instance(), window.get_glfw_window(), nullptr, &raw) != VK_SUCCESS) {
        throw std::runtime_error("[Vulkan] failed to create window surface (GLFW VK_ERROR)");
    }
    surface_ = vk::raii::SurfaceKHR{context.instance(), raw};
}

vk::Extent2D Surface::framebuffer_extent() const
{
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_.get_glfw_window(), &width, &height);
    return {
        width > 0 ? static_cast<uint32_t>(width) : 0u,
        height > 0 ? static_cast<uint32_t>(height) : 0u
    };
}

bool Surface::wait_for_nonzero_extent(vk::Extent2D& out_extent) const
{
    vk::Extent2D extent{};
    while ((extent.width == 0 || extent.height == 0) && !window_.quit_requested()) {
        glfwWaitEventsTimeout(0.01);
        extent = framebuffer_extent();
    }
    if (window_.quit_requested()) return false;
    out_extent = extent;
    return true;
}
} // namespace xel::backend::vulkan
