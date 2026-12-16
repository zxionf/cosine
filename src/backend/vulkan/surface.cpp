#include "surface.hpp"

#include <stdexcept>

namespace xel::backend::vulkan
{
Surface::Surface(VulkanContext& context, vk::SurfaceKHR raw, WindowState& state)
: state_{state}
{
    if (raw == vk::SurfaceKHR{}) {
        throw std::runtime_error("[Vulkan] null surface handle");
    }
    surface_ = vk::raii::SurfaceKHR{context.instance(), raw};
}

vk::Extent2D Surface::framebuffer_extent() const
{
    const FramebufferSize size = state_.framebuffer_size();
    return {size.width, size.height};
}
} // namespace xel::backend::vulkan
