#pragma once

#include "graphics/drawable.hpp"
#include "graphics/frame_buffer.hpp"
#include "graphics/frame_stats.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/texture.hpp"
#include "graphics/texture_resource.hpp"
#include "graphics/texture_resource.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace xel::backend
{
struct CaptureOptions
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float pixel_scale = 1.0f;
    glm::vec4 clear_color{0.0f, 0.0f, 0.0f, 0.0f};
    std::optional<float> time_seconds;
};

class RenderBackend
{
public:
    virtual ~RenderBackend() = default;

    virtual graphics::FontAtlas& font_atlas() = 0;
    virtual const graphics::FrameStats& stats() const = 0;
    // 字体加载诊断：默认实现供无字体链的宿主使用
    virtual bool font_cjk_loaded() const { return true; }
    virtual std::string font_status() const { return {}; }
    virtual std::string font_warning() const { return {}; }

    // 纹理：后端自己分配与回收槽位 返回带世代的句柄（0 = 失败）
    // 槽位回收后旧句柄会失效（渲染时落到占位棋盘） 不会画成别的图
    virtual graphics::TextureHandle create_texture(std::uint32_t width, std::uint32_t height,
                                                   const unsigned char* rgba,
                                                   graphics::TextureFormat format,
                                                   graphics::TextureWrap wrap,
                                                   graphics::TextureFilter filter =
                                                       graphics::TextureFilter::Linear) = 0;
    // 返回是否真的释放了一个活着的句柄（重复销毁 / 无效句柄返回 false）
    virtual bool destroy_texture(graphics::TextureHandle handle) = 0;
    virtual void set_texture_name(graphics::TextureHandle handle, std::string name) = 0;
    // 当前未释放的图片槽数与容量
    virtual std::uint32_t live_texture_count() const = 0;
    virtual std::uint32_t max_texture_slots() const = 0;

    virtual std::vector<graphics::TextureResource> texture_resources() const = 0;

    virtual void set_scale(float scale) = 0;
    virtual float scale() const = 0;

    virtual graphics::FrameBuffer capture_frame(const graphics::Drawable& drawable,
                                                const CaptureOptions& options) = 0;

    virtual std::vector<unsigned char> capture(const graphics::Drawable& drawable,
                                               std::uint32_t width, std::uint32_t height) = 0;
};
} // namespace xel::backend
