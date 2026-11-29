#pragma once

#include "drawable.hpp"

#include <functional>

#include <glm/glm.hpp>

namespace xel::graphics
{
class Rectangle : public Drawable
{
public:
    Rectangle(float x, float y, float w, float h, glm::vec4 color)
    : x_{x}, y_{y}, w_{w}, h_{h}, color_{color}
    {}

    void append_to(DrawList& list) const override
    {
        // 纯色用 1×1 白纹理槽（slot 0）：不依赖字体图集，也就不需要在
        // 全局 set_active_font_atlas() 之后才能画对。矩形是最底层图元，
        // 不应该与 FreeType 有任何关系。
        list.set_texture(TextureSlot::White);
        auto& batch = list.batch();
        // 1×1 纹理的中心：任何滤波下都是纯白，不会采到邻居像素。
        const glm::vec2 uv = kWhiteUv;
        // 四条边对齐物理像素网格：否则边缘像素覆盖率不足 1，
        // 与相邻图元之间会露出下层内容。
        const glm::vec4 r = list.snap_rect({x_, y_, w_, h_});
        const float x0 = r.x;
        const float y0 = r.y;
        const float x1 = r.x + r.z;
        const float y1 = r.y + r.w;
        // 管线使用预乘 alpha 混合（One / OneMinusSrcAlpha）；
        // 半透明矩形必须先把 rgb 乘以 alpha，否则会显得过亮。
        const glm::vec4 color{color_.r * color_.a, color_.g * color_.a,
                              color_.b * color_.a, color_.a};
        const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
        batch.add_vertex({x0, y0}, color, uv);
        batch.add_vertex({x1, y0}, color, uv);
        batch.add_vertex({x1, y1}, color, uv);
        batch.add_vertex({x0, y1}, color, uv);

        batch.indices.insert(batch.indices.end(), {
            base,
            base + 1,
            base + 2,
            base + 2,
            base + 3,
            base
        });
    }

    bool hit_test(float x, float y) const
    {
        return x >= x_ && x <= x_ + w_ && y >= y_ && y <= y_ + h_;
    }

    TextureSlot texture_slot() const override { return TextureSlot::White; }

    std::function<void()> on_click_;
private:
    float x_, y_, w_, h_;
    glm::vec4 color_;
};
} // namespace xel::graphics
