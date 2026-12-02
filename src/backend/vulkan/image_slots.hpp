#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"

#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend::vulkan
{
// 用户图片槽（graphics::kMaxImageSlots 个）：上传 / 清空 / 未上传时绑定 8×8 占位棋盘。
//
// 只管图像本身与元数据；描述符回写由持有描述符集的 Renderer 负责（它才知道 set 的排布）。
class ImageSlots
{
public:
    ImageSlots(VulkanContext& context, VulkanResources& resources);

    ImageSlots(const ImageSlots&) = delete;
    ImageSlots& operator=(const ImageSlots&) = delete;

    // 尺寸可变：重新上传会丢掉旧图像。颜色格式固定 RGBA8 sRGB。
    bool upload(uint32_t index, uint32_t width, uint32_t height, const unsigned char* rgba);
    void clear(uint32_t index);
    void set_name(uint32_t index, std::string name);

    bool valid(uint32_t index) const;
    uint32_t width(uint32_t index) const;
    uint32_t height(uint32_t index) const;
    const std::string& name(uint32_t index) const;
    // 采样用：已上传返回自己的 view，否则返回占位棋盘。
    vk::ImageView view(uint32_t index) const;

private:
    void create_placeholder();
    bool inside(uint32_t index) const { return index < slots_.size(); }

    struct Slot
    {
        vk::raii::Image image = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        vk::raii::ImageView view = nullptr;
        std::string name;
        uint32_t width = 0;
        uint32_t height = 0;
        bool valid = false;
    };

    VulkanContext& context_;
    VulkanResources& resources_;
    vk::raii::Image placeholder_image_ = nullptr;
    vk::raii::DeviceMemory placeholder_memory_ = nullptr;
    vk::raii::ImageView placeholder_view_ = nullptr;
    std::vector<Slot> slots_;
};
} // namespace xel::backend::vulkan
