#pragma once

#include "../../graphics/texture.hpp"
#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"

#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend::vulkan
{
// 用户图片槽：分配 / 上传（含 mipmap）/ 释放 / 句柄校验
//
// 只管图像本身与元数据；描述符回写由持有描述符集的 Renderer 负责（它才知道 set 的排布）
class ImageSlots
{
public:
    ImageSlots(VulkanContext& context, VulkanResources& resources);

    ImageSlots(const ImageSlots&) = delete;
    ImageSlots& operator=(const ImageSlots&) = delete;

    // 分配一个空槽并上传：返回带世代的句柄 槽满 / 参数非法返回 kNoTexture
    graphics::TextureHandle create(uint32_t width, uint32_t height, const unsigned char* rgba,
                                   graphics::TextureFormat format, graphics::TextureWrap wrap,
                                   graphics::TextureFilter filter);
    // 释放：销毁图像并把槽还回池子 世代号 +1 使旧句柄失效
    bool destroy(graphics::TextureHandle handle);

    void set_name(graphics::TextureHandle handle, std::string name);
    // 已上传且世代匹配的槽索引；否则 kMaxImageSlots（越界哨兵）
    uint32_t resolve(graphics::TextureHandle handle) const;

    bool valid(uint32_t index) const;
    uint32_t width(uint32_t index) const;
    uint32_t height(uint32_t index) const;
    uint32_t live_count() const { return live_; }
    const std::string& name(uint32_t index) const;
    // 采样用：槽自己的 view / sampler
    vk::ImageView view(uint32_t index) const;
    vk::Sampler sampler(uint32_t index) const;
    // 槽当前有效时对应的句柄（带世代）；无效返回 kNoTexture
    graphics::TextureHandle handle(uint32_t index) const;
    // 未上传 / 失效句柄采样的 8×8 棋盘
    vk::ImageView placeholder_view() const { return *placeholder_view_; }
    vk::ImageLayout layout() const { return vk::ImageLayout::eShaderReadOnlyOptimal; }

private:
    void create_placeholder();
    void create_samplers();
    void generate_mipmaps(vk::raii::CommandBuffer& command_buffer, const vk::raii::Image& image,
                          uint32_t width, uint32_t height, uint32_t mip_levels,
                          vk::ImageAspectFlags aspect);
    bool inside(uint32_t index) const { return index < slots_.size(); }

    struct Slot
    {
        vk::raii::Image image = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        vk::raii::ImageView view = nullptr;
        std::string name;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mip_levels = 0;
        // 槽的世代号：每次释放 +1 句柄里的世代不一致就判为失效
        uint32_t generation = 0;
        graphics::TextureWrap wrap = graphics::TextureWrap::Clamp;
        graphics::TextureFilter filter = graphics::TextureFilter::Linear;
        bool valid = false;
    };

    VulkanContext& context_;
    VulkanResources& resources_;
    vk::raii::Image placeholder_image_ = nullptr;
    vk::raii::DeviceMemory placeholder_memory_ = nullptr;
    vk::raii::ImageView placeholder_view_ = nullptr;
    vk::raii::Sampler clamp_sampler_ = nullptr;
    vk::raii::Sampler repeat_sampler_ = nullptr;
    vk::raii::Sampler nearest_clamp_sampler_ = nullptr;
    vk::raii::Sampler nearest_repeat_sampler_ = nullptr;
    std::vector<Slot> slots_;
    std::vector<uint32_t> free_slots_;
    uint32_t live_ = 0;
};
} // namespace xel::backend::vulkan
