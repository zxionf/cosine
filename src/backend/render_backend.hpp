#pragma once

#include "graphics/drawable.hpp"
#include "graphics/frame_stats.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/texture_resource.hpp"
#include "platform/png_writer.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend
{
class RenderBackend
{
public:
    virtual ~RenderBackend() = default;

    virtual graphics::FontAtlas& font_atlas() = 0;
    virtual const graphics::FrameStats& stats() const = 0;

    // 图片槽：应用层只认这组能力，不依赖具体 Vulkan 实现。
    virtual bool upload_texture(std::uint32_t image_index, std::uint32_t width,
                                std::uint32_t height, const unsigned char* rgba) = 0;
    virtual void clear_texture(std::uint32_t image_index) = 0;
    virtual void set_image_name(std::uint32_t image_index, std::string name) = 0;
    virtual std::uint32_t max_image_slots() const = 0;

    virtual std::vector<graphics::TextureResource> texture_resources() const = 0;

    virtual void set_scale(float scale) = 0;
    virtual float scale() const = 0;

    virtual std::vector<unsigned char> capture(const graphics::Drawable& drawable,
                                               std::uint32_t width, std::uint32_t height) = 0;
};
} // namespace xel::backend
