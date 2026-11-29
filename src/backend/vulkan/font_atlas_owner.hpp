#pragma once

// ── 设备级字体图集：一份纹理，所有窗口共享 ────────────────────────
//
// 字体图集是 2048² RGBA8（16MB）+ FreeType face + 全部字形元数据。它**不因窗口
// 而变**，所以不能塞在 `Renderer` 里 —— 多窗口会各建一份，还会让全局
// `active_font_atlas()` 指向谁变成未定义行为。
//
// 归属：`VulkanContext` 之后、`Renderer` 之前。多个 `Renderer` 持同一个实例的引用。
//
//    VulkanContext context;
//    VulkanResources resources{context};
//    FontAtlasOwner fonts{context, resources};   // 1 份
//    Renderer renderer{context, resources, fonts};   // 每窗口一个

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"

#include "../../graphics/font_atlas.hpp"
#include "../../graphics/font_face.hpp"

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

    // descriptor 写 set 时用（字体在 slot 1，即 TextureSlot::Texture）。
    vk::ImageView view() const { return *view_; }
    vk::Sampler sampler() const { return *sampler_; }

    // 字号变化时更新字形栅格化比例（影响后续按需加载的字形）。
    void set_pixel_ratio(float ratio) { atlas_.set_pixel_ratio(ratio); }

    // 把新增字形的脏矩形上传到 GPU。每帧调用，无变化时是空操作。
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
};
} // namespace xel::backend::vulkan
