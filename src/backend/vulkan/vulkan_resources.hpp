#pragma once

#include "vulkan_context.hpp"

#include <utility>

namespace xel::backend::vulkan
{
// Vulkan 资源工具：image / buffer / 单次命令
//
// 无状态的纯工具层 不拥有任何「逻辑资源」
class VulkanResources
{
public:
    explicit VulkanResources(VulkanContext& context);

    VulkanResources(const VulkanResources&) = delete;
    VulkanResources& operator=(const VulkanResources&) = delete;

    // 命令
    vk::raii::CommandBuffer begin_single_time_commands();
    void end_single_time_commands(vk::raii::CommandBuffer&& command_buffer);

    // image
    std::pair<vk::raii::Image, vk::raii::DeviceMemory> create_image(
        uint32_t width, uint32_t height, vk::Format format, vk::ImageTiling tiling,
        vk::ImageUsageFlags usage, vk::MemoryPropertyFlags properties, uint32_t mip_levels = 1);

    vk::raii::ImageView create_image_view(const vk::Image& image, vk::Format format,
                                          vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor,
                                          uint32_t mip_levels = 1);

    void copy_buffer_to_image(vk::raii::CommandBuffer& command_buffer,
                              const vk::raii::Buffer& buffer, vk::raii::Image& image,
                              uint32_t width, uint32_t height,
                              vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor);

    // 只覆盖三种常用转换；其他组合是编程错误 直接抛
    void transition_image_layout(vk::raii::CommandBuffer& command_buffer,
                                 const vk::raii::Image& image,
                                 vk::ImageLayout old_layout, vk::ImageLayout new_layout,
                                 vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor);

    // 深度附件格式：按可用性降级返回纯深度格式（不含模板 避免 aspect 变成 Depth|Stencil）
    vk::Format find_depth_format();

    // buffer
    std::pair<vk::raii::Buffer, vk::raii::DeviceMemory> create_buffer(
        vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags properties);

    void copy_buffer(vk::raii::Buffer& src, vk::raii::Buffer& dst, vk::DeviceSize size);

    uint32_t find_memory_type(uint32_t type_filter, vk::MemoryPropertyFlags properties);

    VulkanContext& context() { return context_; }

private:
    VulkanContext& context_;
    vk::raii::CommandPool upload_pool_ = nullptr;
};
} // namespace xel::backend::vulkan
