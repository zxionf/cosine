#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"
#include "surface.hpp"
#include <vector>

namespace xel::backend::vulkan
{
class SwapChain
{
public:
    SwapChain(VulkanContext& context, Surface& surface, VulkanResources& resources);

    vk::Extent2D extent() const { return swap_chain_extent_; }
    auto& surface_format()      { return swap_chain_surface_format_; }
    auto& images()              { return swap_chain_images_; }
    auto& image_views()         { return swap_chain_image_views_; }
    auto& handle()              { return swap_chain_; }

    // 深度附件与交换链图像一一对应：图像数（≥3）与 frames-in-flight（2）不等 共用会竞争
    vk::Format depth_format() const { return depth_format_; }
    vk::PresentModeKHR present_mode() const { return present_mode_; }
    vk::Image depth_image(uint32_t index) const { return *depth_[index].image; }
    vk::ImageView depth_view(uint32_t index) const { return *depth_[index].view; }

    // 重建 swapchain（含 image view 与逐图深度）
    // 窗口缩到 0 尺寸（最小化）或已请求退出时不建 返回 false
    // 不在这里等窗口恢复：内部嵌套泵事件会与消息循环重入
    bool recreate();
    void cleanup();

    // 帧时序用的窗口状态转发（平台窗口实现 WindowState）
    bool quit_requested() const { return surface_.window_state().quit_requested(); }
    // 取走 resize 标记 取后复位
    bool take_resize_flag();

private:
    void create_swap_chain();
    void create_image_views();
    void create_depth_resources();

    vk::SurfaceFormatKHR choose_swap_surface_format(const std::vector<vk::SurfaceFormatKHR>& available_formats);
    vk::CompositeAlphaFlagBitsKHR choose_composite_alpha(const vk::SurfaceCapabilitiesKHR& capabilities);
    vk::PresentModeKHR choose_swap_chain_present_mode(const std::vector<vk::PresentModeKHR>& available_present_modes);
    vk::Extent2D choose_swap_chain_extent(const vk::SurfaceCapabilitiesKHR& capabilities);
    uint32_t choose_swap_min_image_count(const vk::SurfaceCapabilitiesKHR& capabilities);


    vk::raii::SwapchainKHR swap_chain_ = nullptr;
    std::vector<vk::Image> swap_chain_images_;
    vk::SurfaceFormatKHR   swap_chain_surface_format_;
    vk::Extent2D           swap_chain_extent_;
    vk::PresentModeKHR     present_mode_ = vk::PresentModeKHR::eFifo;

    std::vector<vk::raii::ImageView> swap_chain_image_views_;

    struct DepthBuffer
    {
        vk::raii::Image        image = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        vk::raii::ImageView    view = nullptr;
    };
    std::vector<DepthBuffer> depth_;
    vk::Format               depth_format_ = vk::Format::eUndefined;

    VulkanContext& context_;
    VulkanResources& resources_;
    Surface& surface_;
};
} // namespace xel::backend::vulkan