#pragma once

#include "camera.hpp"

#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace gdemo
{
namespace graphics = xel::graphics;

// 立即模式画布：世界坐标进，顶点进 DrawList。只依赖 graphics，不碰 UI 与 Vulkan。
// 它实现 graphics::Drawable，所以同一份内容既能进窗口帧，也能离屏导出 PNG。
class Canvas final : public graphics::Drawable
{
public:
    void begin(graphics::FontAtlas* atlas, const Camera& camera, glm::vec2 viewport);

    const Camera& camera() const { return camera_; }
    glm::vec2 viewport() const { return viewport_; }

    // 世界空间图元：pos 为左上角，size 为世界尺寸，线宽/字号随 zoom 换算。
    void rect(glm::vec2 pos, glm::vec2 size, glm::vec4 color);
    void gradient_rect(glm::vec2 pos, glm::vec2 size, glm::vec4 top, glm::vec4 bottom);
    void rounded_rect(glm::vec2 pos, glm::vec2 size, float radius, glm::vec4 color);
    void outline(glm::vec2 pos, glm::vec2 size, float width, glm::vec4 color);
    void line(glm::vec2 a, glm::vec2 b, float width, glm::vec4 color);
    void dashed_line(glm::vec2 a, glm::vec2 b, float width, float dash, float gap, glm::vec4 color);
    void triangle(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec4 color);
    void circle(glm::vec2 center, float radius, glm::vec4 color);
    void ring(glm::vec2 center, float radius, float thickness, glm::vec4 color);
    void polyline(std::span<const glm::vec2> points, float width, glm::vec4 color);
    void grid(glm::vec2 min, glm::vec2 max, float step, glm::vec4 color);
    // 采样某个纹理槽的一块 UV 区域（默认整张），用于把 GPU 上的图直接画出来。
    void image(glm::vec2 pos, glm::vec2 size, uint32_t texture_slot,
               glm::vec2 uv0 = {0.0f, 0.0f}, glm::vec2 uv1 = {1.0f, 1.0f},
               glm::vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f});
    void text(glm::vec2 pos, float size, std::string_view text, glm::vec4 color);
    float text_width(std::string_view text, float size) const;

    void push_clip(glm::vec2 pos, glm::vec2 size);
    void pop_clip();

    // 屏幕空间：不受相机缩放影响，HUD 用它。
    void screen_rect(glm::vec2 pos, glm::vec2 size, glm::vec4 color);
    void screen_text(glm::vec2 pos, float size, std::string_view text, glm::vec4 color);

    const std::vector<graphics::DrawBatch>& batches() const { return list_.batches(); }
    std::size_t batch_count() const { return list_.batches().size(); }
    std::size_t vertex_count() const;
    std::size_t index_count() const;

    void append_to(graphics::DrawList& out) const override;
    graphics::TextureSlot texture_slot() const override { return graphics::TextureSlot::Texture; }

private:
    void quad(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d, glm::vec4 color);
    void quad_gradient(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d,
                       glm::vec4 ca, glm::vec4 cb);
    void fan(glm::vec2 center, float radius, int segments, glm::vec4 color);
    void band(glm::vec2 center, float outer, float inner, int segments, glm::vec4 color);
    void strip(glm::vec2 a, glm::vec2 b, float screen_width, glm::vec4 color);
    glm::vec2 white_uv() const;
    glm::vec2 screen_of(glm::vec2 world) const { return camera_.to_screen(world); }
    float screen_length(float world_length) const;

    graphics::DrawList list_;
    Camera camera_{};
    glm::vec2 viewport_{0.0f, 0.0f};
    graphics::FontAtlas* atlas_ = nullptr;
};
} // namespace gdemo
