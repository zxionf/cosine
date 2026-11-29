#pragma once

// ── Vulkan 资源工具：image / buffer / 单次命令 ─────────────────────
//
// 无状态的纯工具层。不拥有任何「逻辑资源」（pipeline、字体、图片槽），
// 只提供「怎么在设备上开一块内存、怎么上传、怎么转 layout」。
//
// 抽出的动机有两个：
//   1. `Renderer` 之前 1249 行里约 250 行是这种样板代码，和「怎么画」混在一起。
//   2. `FontAtlasOwner` 也需要它（建字体纹理、脏矩形上传），但那东西**不属于
//      任何窗口**，不能塞在 `Renderer` 里 —— 否则多窗口会各建一份。
//
// 上传用的 command pool 也在这里（`eTransient`，一次性命令专用），
// 与帧循环的 pool（`eResetCommandBuffer`）分开。

#include "vulkan_context.hpp"

#include <utility>

namespace xel::backend::vulkan
{
class VulkanResources
{
public:
    explicit VulkanResources(VulkanContext& context);

    VulkanResources(const VulkanResources&) = delete;
    VulkanResources& operator=(const VulkanResources&) = delete;

    // ── 命令 ────────────────────────────────────────────────────
    vk::raii::CommandBuffer begin_single_time_commands();
    void end_single_time_commands(vk::raii::CommandBuffer&& command_buffer);

    // ── image ───────────────────────────────────────────────────
    std::pair<vk::raii::Image, vk::raii::DeviceMemory> create_image(
        uint32_t width, uint32_t height, vk::Format format, vk::ImageTiling tiling,
        vk::ImageUsageFlags usage, vk::MemoryPropertyFlags properties);

    vk::raii::ImageView create_image_view(const vk::Image& image, vk::Format format);

    void copy_buffer_to_image(vk::raii::CommandBuffer& command_buffer,
                              const vk::raii::Buffer& buffer, vk::raii::Image& image,
                              uint32_t width, uint32_t height);

    // 只覆盖三种常用转换；其他组合是编程错误，直接抛。
    void transition_image_layout(vk::raii::CommandBuffer& command_buffer,
                                 const vk::raii::Image& image,
                                 vk::ImageLayout old_layout, vk::ImageLayout new_layout);

    // ── buffer ──────────────────────────────────────────────────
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
