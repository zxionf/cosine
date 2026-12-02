#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"

#include "../../graphics/text/font_atlas.hpp"
#include "../../graphics/text/font_face.hpp"

#include <cstdint>

namespace xel::backend::vulkan
{
class FontAtlasOwner
{
public:
    FontAtlasOwner(VulkanContext& context, VulkanResources& resources);
    ~FontAtlasOwner() = default;

    FontAtlasOwner(const FontAtlasOwner&) = delete;
    FontAtlasOwner& operator=(const FontAtlasOwner&) = delete;

    graphics::FontAtlas& atlas() { return atlas_; }
    const graphics::FontAtlas& atlas() const { return atlas_; }

    vk::ImageView view() const { return *view_; }
    vk::Sampler sampler() const { return *sampler_; }
    // 放大基准字形时用：就近采样，不做双线性模糊。
    vk::Sampler nearest_sampler() const { return *nearest_sampler_; }

    void set_pixel_ratio(float ratio) { atlas_.set_pixel_ratio(ratio); }

    void sync_texture();

private:
    void create_atlas();
    void create_texture();
    void create_sampler();

    VulkanContext& context_;
    VulkanResources& resources_;

    graphics::FontAtlas atlas_;
    graphics::FontFace face_;
    uint64_t revision_ = 0;

    vk::raii::Image image_ = nullptr;
    vk::raii::DeviceMemory image_memory_ = nullptr;
    vk::raii::ImageView view_ = nullptr;
    vk::raii::Sampler sampler_ = nullptr;
    vk::raii::Sampler nearest_sampler_ = nullptr;
};
} // namespace xel::backend::vulkan
