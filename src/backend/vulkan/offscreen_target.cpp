#include "offscreen_target.hpp"

namespace xel::backend::vulkan
{
bool OffscreenTarget::ensure(VulkanContext& context, VulkanResources& resources,
                             const RenderTargetSpec& spec)
{
    if (spec.width == 0 || spec.height == 0) return false;
    const bool same_format = spec.color_format == spec_.color_format;
    const bool same_depth = spec.with_depth == spec_.with_depth &&
                            (spec.depth_format == vk::Format::eUndefined ||
                             spec.depth_format == spec_.depth_format);
    if (valid_ && spec_.width == spec.width && spec_.height == spec.height &&
        same_format && same_depth) {
        return false;
    }

    // 旧目标可能还在旧命令缓冲里 换尺寸或格式前等设备静止
    if (valid_) context.graphics_queue().waitIdle();

    image_ = nullptr;
    memory_ = nullptr;
    view_ = nullptr;
    depth_image_ = nullptr;
    depth_memory_ = nullptr;
    depth_view_ = nullptr;
    valid_ = false;
    color_layout_ = vk::ImageLayout::eUndefined;

    vk::Format depth_format = spec.depth_format;
    if (spec.with_depth && depth_format == vk::Format::eUndefined) {
        depth_format = resources.find_depth_format();
    }

    RenderTargetSpec actual = spec;
    actual.depth_format = spec.with_depth ? depth_format : vk::Format::eUndefined;

    {
        auto [image, memory] = resources.create_image(
            actual.width, actual.height, actual.color_format, vk::ImageTiling::eOptimal,
            vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc,
            vk::MemoryPropertyFlagBits::eDeviceLocal);
        image_ = std::move(image);
        memory_ = std::move(memory);
        view_ = resources.create_image_view(*image_, actual.color_format);
    }

    if (actual.with_depth) {
        auto [image, memory] = resources.create_image(
            actual.width, actual.height, actual.depth_format, vk::ImageTiling::eOptimal,
            vk::ImageUsageFlagBits::eDepthStencilAttachment,
            vk::MemoryPropertyFlagBits::eDeviceLocal);
        depth_image_ = std::move(image);
        depth_memory_ = std::move(memory);
        depth_view_ = resources.create_image_view(*depth_image_, actual.depth_format,
                                                  vk::ImageAspectFlagBits::eDepth);
        vk::raii::CommandBuffer cmd = resources.begin_single_time_commands();
        resources.transition_image_layout(cmd, depth_image_,
                                          vk::ImageLayout::eUndefined,
                                          vk::ImageLayout::eDepthStencilAttachmentOptimal,
                                          vk::ImageAspectFlagBits::eDepth);
        resources.end_single_time_commands(std::move(cmd));
    }

    spec_ = actual;
    valid_ = true;
    ++allocation_count_;
    return true;
}

RenderTarget OffscreenTarget::render_target() const
{
    RenderTarget target;
    if (!valid_) return target;
    target.image = *image_;
    target.view = *view_;
    target.extent = vk::Extent2D{spec_.width, spec_.height};
    target.format = spec_.color_format;
    target.initial_layout = color_layout_;
    target.final_layout = vk::ImageLayout::eTransferSrcOptimal;
    target.is_swapchain = false;
    if (spec_.with_depth) {
        target.depth_image = *depth_image_;
        target.depth_view = *depth_view_;
        target.depth_format = spec_.depth_format;
    }
    return target;
}
} // namespace xel::backend::vulkan
