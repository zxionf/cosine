#include "swap_chain.hpp"

#include <iostream>
#include <stdexcept>

namespace xel::backend::vulkan
{
SwapChain::SwapChain(VulkanContext& context, Surface& surface)
: context_{context}, surface_{surface}
{
    create_swap_chain();
    create_image_views();
}

bool SwapChain::take_resize_flag()
{
    Window& window = surface_.window();
    if (!window.was_window_resized()) return false;
    window.reset_window_resized_flag();
    return true;
}

void SwapChain::cleanup()
{
    swap_chain_image_views_.clear();
    swap_chain_ = nullptr;
}

void SwapChain::recreate()
{
    // 等窗口恢复成非零尺寸（最小化时为 0）；窗口已请求退出则放弃重建。
    vk::Extent2D framebuffer_extent{};
    if (!surface_.wait_for_nonzero_extent(framebuffer_extent)) {
        return;
    }

    context_.device().waitIdle();

    cleanup();

    create_swap_chain();
    create_image_views();
}

void SwapChain::create_swap_chain()
{
    vk::SurfaceCapabilitiesKHR surface_capabilities = context_.physical_device().getSurfaceCapabilitiesKHR(surface_.handle());
    swap_chain_extent_ = choose_swap_chain_extent(surface_capabilities);
    uint32_t min_image_count = choose_swap_min_image_count(surface_capabilities);

    std::vector<vk::SurfaceFormatKHR> available_formats = context_.physical_device().getSurfaceFormatsKHR(surface_.handle());
    swap_chain_surface_format_ = choose_swap_surface_format(available_formats);

    std::vector<vk::PresentModeKHR> available_present_modes = context_.physical_device().getSurfacePresentModesKHR(surface_.handle());
    vk::PresentModeKHR present_mode = choose_swap_chain_present_mode(available_present_modes);

    vk::SwapchainCreateInfoKHR swapChainCreateInfo{
        .surface       = surface_.handle(),
        .minImageCount    = min_image_count,
        .imageFormat      = swap_chain_surface_format_.format,
        .imageColorSpace  = swap_chain_surface_format_.colorSpace,
        .imageExtent      = swap_chain_extent_,
        .imageArrayLayers = 1,
        .imageUsage       = vk::ImageUsageFlagBits::eColorAttachment,
        .imageSharingMode = vk::SharingMode::eExclusive,
        .preTransform     = surface_capabilities.currentTransform,
        .compositeAlpha   = vk::CompositeAlphaFlagBitsKHR::eOpaque,
        // .compositeAlpha   = vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
        .presentMode      = present_mode,
        .clipped          = true
    };

    swap_chain_ = vk::raii::SwapchainKHR{context_.device(), swapChainCreateInfo};
    swap_chain_images_ = swap_chain_.getImages();
    if (swap_chain_images_.empty()) {
        throw std::runtime_error("[Swapchain] driver returned zero swapchain images");
    }
}

void SwapChain::create_image_views()
{
    if (!swap_chain_image_views_.empty()) {
        throw std::runtime_error("[Swapchain] image views already exist before creation");
    }
    if (swap_chain_images_.empty()) {
        throw std::runtime_error("[Swapchain] cannot create image views: no images");
    }

    vk::ImageViewCreateInfo image_view_create_info{
        .viewType = vk::ImageViewType::e2D,
        .format   = swap_chain_surface_format_.format,
        .subresourceRange = { vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1}
    };

    for (auto& image : swap_chain_images_) {
        image_view_create_info.image = image;
        swap_chain_image_views_.emplace_back(context_.device(), image_view_create_info);
    }
}

vk::SurfaceFormatKHR SwapChain::choose_swap_surface_format(const std::vector<vk::SurfaceFormatKHR>& available_formats) {
    if (available_formats.empty()) {
        throw std::runtime_error("[Swapchain] surface exposes no formats");
    }
    const auto format_it = std::ranges::find_if(available_formats, [](const auto& format){
        return format.format == vk::Format::eB8G8R8A8Srgb && format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
    });
    return format_it != available_formats.end() ? *format_it : available_formats[0];
}

vk::PresentModeKHR SwapChain::choose_swap_chain_present_mode(const std::vector<vk::PresentModeKHR>& available_present_modes) {
    // assert(std::ranges::any_of(available_present_modes, [](auto presentMode) { return presentMode == vk::PresentModeKHR::eFifo; }));
    // return std::ranges::any_of(available_present_modes, [](const vk::PresentModeKHR value) { return vk::PresentModeKHR::eMailbox == value; }) ?
    //         vk::PresentModeKHR::eMailbox :
    //         vk::PresentModeKHR::eFifo;
    if (available_present_modes.empty()) {
        throw std::runtime_error("[Swapchain] surface exposes no present modes");
    }
    auto result = std::ranges::any_of(available_present_modes, [](const vk::PresentModeKHR value) { return vk::PresentModeKHR::eMailbox == value; }) ?
            vk::PresentModeKHR::eMailbox :
            vk::PresentModeKHR::eFifo;
    // if (result == vk::PresentModeKHR::eMailbox) std::cout << "present mode: Mailbox" << std::endl;
    // if (result == vk::PresentModeKHR::eFifo) std::cout << "present mode: FIFO" << std::endl;
    return result;
}

vk::Extent2D SwapChain::choose_swap_chain_extent(const vk::SurfaceCapabilitiesKHR& capabilities)
{
    if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
        return capabilities.currentExtent;
    }
    const vk::Extent2D framebuffer = surface_.framebuffer_extent();
    return {
        std::clamp<uint32_t>(framebuffer.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
        std::clamp<uint32_t>(framebuffer.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height)
    };
}

uint32_t SwapChain::choose_swap_min_image_count(const vk::SurfaceCapabilitiesKHR& capabilities)
{
    auto min_image_count = std::max(3u, capabilities.minImageCount);
    if ((0 < capabilities.maxImageCount) && (capabilities.maxImageCount < min_image_count)) {
        min_image_count = capabilities.maxImageCount;
    }
    return min_image_count;
}
}
