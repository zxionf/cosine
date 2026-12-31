#include "swap_chain.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace
{
bool vsync_disabled_from_env()
{
    const char* raw = std::getenv("COSINE_VSYNC");
    if (raw == nullptr || raw[0] == '\0') return false;
    std::string value(raw);
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value == "0" || value == "false" || value == "off";
}
} // namespace

namespace xel::backend::vulkan
{
SwapChain::SwapChain(VulkanContext& context, Surface& surface, VulkanResources& resources)
: context_{context}, resources_{resources}, surface_{surface}
{
    create_swap_chain();
    create_image_views();
    create_depth_resources();
}

bool SwapChain::take_resize_flag()
{
    return surface_.window_state().take_resize_flag();
}

void SwapChain::cleanup()
{
    depth_.clear();
    swap_chain_image_views_.clear();
    swap_chain_ = nullptr;
}

bool SwapChain::recreate()
{
    // 最小化时尺寸为 0：建不了 swapchain 直接返回 false 让调用方跳过这一帧
    const vk::Extent2D extent = surface_.framebuffer_extent();
    if (extent.width == 0 || extent.height == 0) return false;
    if (surface_.window_state().quit_requested()) return false;

    context_.device().waitIdle();

    cleanup();

    create_swap_chain();
    create_image_views();
    create_depth_resources();
    return true;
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
    present_mode_ = present_mode;

    vk::ImageUsageFlags image_usage = vk::ImageUsageFlagBits::eColorAttachment;
    if ((surface_capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferSrc) !=
        static_cast<vk::ImageUsageFlags>(0)) {
        image_usage |= vk::ImageUsageFlagBits::eTransferSrc;
    }
    if ((surface_capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst) !=
        static_cast<vk::ImageUsageFlags>(0)) {
        image_usage |= vk::ImageUsageFlagBits::eTransferDst;
    }
    vk::SwapchainCreateInfoKHR swapChainCreateInfo{
        .surface       = surface_.handle(),
        .minImageCount    = min_image_count,
        .imageFormat      = swap_chain_surface_format_.format,
        .imageColorSpace  = swap_chain_surface_format_.colorSpace,
        .imageExtent      = swap_chain_extent_,
        .imageArrayLayers = 1,
        .imageUsage       = image_usage,
        .imageSharingMode = vk::SharingMode::eExclusive,
        .preTransform     = surface_capabilities.currentTransform,
        .compositeAlpha   = choose_composite_alpha(surface_capabilities),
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

void SwapChain::create_depth_resources()
{
    depth_format_ = resources_.find_depth_format();
    depth_.clear();
    depth_.reserve(swap_chain_images_.size());

    for (size_t i = 0; i < swap_chain_images_.size(); ++i) {
        DepthBuffer buffer;
        std::tie(buffer.image, buffer.memory) = resources_.create_image(
            swap_chain_extent_.width, swap_chain_extent_.height, depth_format_,
            vk::ImageTiling::eOptimal, vk::ImageUsageFlagBits::eDepthStencilAttachment,
            vk::MemoryPropertyFlagBits::eDeviceLocal);
        buffer.view = resources_.create_image_view(*buffer.image, depth_format_,
                                                   vk::ImageAspectFlagBits::eDepth);
        depth_.push_back(std::move(buffer));
    }

    // 创建时一次性转到深度附件布局：之后每帧的 beginRendering 直接清写 不需要再转
    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    for (auto& buffer : depth_) {
        resources_.transition_image_layout(command_buffer, buffer.image, vk::ImageLayout::eUndefined,
                                          vk::ImageLayout::eDepthStencilAttachmentOptimal,
                                          vk::ImageAspectFlagBits::eDepth);
    }
    resources_.end_single_time_commands(std::move(command_buffer));
}

vk::SurfaceFormatKHR SwapChain::choose_swap_surface_format(const std::vector<vk::SurfaceFormatKHR>& available_formats) {    if (available_formats.empty()) {
        throw std::runtime_error("[Swapchain] surface exposes no formats");
    }
    const auto format_it = std::ranges::find_if(available_formats, [](const auto& format){
        return format.format == vk::Format::eB8G8R8A8Srgb && format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
    });
    return format_it != available_formats.end() ? *format_it : available_formats[0];
}

vk::CompositeAlphaFlagBitsKHR SwapChain::choose_composite_alpha(const vk::SurfaceCapabilitiesKHR& capabilities)
{
    // 安卓上常常只支持 eInherit 桌面首选 eOpaque
    const vk::CompositeAlphaFlagsKHR supported = capabilities.supportedCompositeAlpha;
    for (const auto candidate : {vk::CompositeAlphaFlagBitsKHR::eOpaque,
                                 vk::CompositeAlphaFlagBitsKHR::eInherit,
                                 vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
                                 vk::CompositeAlphaFlagBitsKHR::ePostMultiplied}) {
        if (supported & candidate) return candidate;
    }
    return vk::CompositeAlphaFlagBitsKHR::eOpaque;
}

vk::PresentModeKHR SwapChain::choose_swap_chain_present_mode(const std::vector<vk::PresentModeKHR>& available_present_modes) {
    if (available_present_modes.empty()) {
        throw std::runtime_error("[Swapchain] surface exposes no present modes");
    }
    // 默认 FIFO / VSync：帧率与显示器刷新同步 不空转占用 DWM/GPU。
    // 诊断时可设 COSINE_VSYNC=0 切换到 mailbox/immediate。
    if (!vsync_disabled_from_env()) return vk::PresentModeKHR::eFifo;
    if (std::ranges::any_of(available_present_modes, [](vk::PresentModeKHR value) {
            return value == vk::PresentModeKHR::eMailbox;
        })) {
        return vk::PresentModeKHR::eMailbox;
    }
    if (std::ranges::any_of(available_present_modes, [](vk::PresentModeKHR value) {
            return value == vk::PresentModeKHR::eImmediate;
        })) {
        return vk::PresentModeKHR::eImmediate;
    }
    return vk::PresentModeKHR::eFifo;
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
