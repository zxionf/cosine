#pragma once

#include "render_target.hpp"
#include "vulkan_resources.hpp"

#include <cstdint>

namespace xel::backend::vulkan
{
// 离屏目标的固定描述：尺寸 格式 深度和复用策略由这一个值决定
struct RenderTargetSpec
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    vk::Format color_format = vk::Format::eR8G8B8A8Srgb;
    vk::Format depth_format = vk::Format::eUndefined;
    bool with_depth = true;

    bool operator==(const RenderTargetSpec&) const = default;
};

// 可复用离屏目标：同 spec 重复请求直接复用 image/view/depth
// 生命周期由 Renderer 持有 只通过 RenderTarget 描述给渲染路径
class OffscreenTarget
{
public:
    OffscreenTarget() = default;
    ~OffscreenTarget() = default;

    OffscreenTarget(const OffscreenTarget&) = delete;
    OffscreenTarget& operator=(const OffscreenTarget&) = delete;

    // 返回 true 表示本次重新分配了资源；同 spec 返回 false 并复用
    bool ensure(VulkanContext& context, VulkanResources& resources,
                const RenderTargetSpec& spec);

    const RenderTargetSpec& spec() const { return spec_; }
    bool valid() const { return valid_ && spec_.width > 0 && spec_.height > 0; }

    RenderTarget render_target() const;
    vk::ImageLayout color_layout() const { return color_layout_; }
    void set_color_layout(vk::ImageLayout layout) { color_layout_ = layout; }

    vk::Image image() const { return valid_ ? *image_ : vk::Image{}; }
    vk::ImageView view() const { return valid_ ? *view_ : vk::ImageView{}; }
    vk::Image depth_image() const { return valid_ && spec_.with_depth ? *depth_image_ : vk::Image{}; }
    vk::ImageView depth_view() const { return valid_ && spec_.with_depth ? *depth_view_ : vk::ImageView{}; }

    std::uint32_t allocation_count() const { return allocation_count_; }

private:
    RenderTargetSpec spec_{};
    bool valid_ = false;
    vk::ImageLayout color_layout_ = vk::ImageLayout::eUndefined;
    std::uint32_t allocation_count_ = 0;

    vk::raii::Image image_ = nullptr;
    vk::raii::DeviceMemory memory_{nullptr};
    vk::raii::ImageView view_ = nullptr;

    vk::raii::Image depth_image_ = nullptr;
    vk::raii::DeviceMemory depth_memory_{nullptr};
    vk::raii::ImageView depth_view_ = nullptr;
};
} // namespace xel::backend::vulkan
