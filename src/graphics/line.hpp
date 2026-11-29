#pragma once

#include "drawable.hpp"
#include "font_atlas.hpp"

namespace xel::graphics
{
class Line : public Drawable
{
public:
    Line(float x1, float y1, float x2, float y2, float width, glm::vec4 color)
    : x1_{x1}, y1_{y1}, x2_{x2}, y2_{y2}, width_{width}, color_{color}
    {}

    void append_to(DrawList& list) const override
    {
        list.set_texture(TextureSlot::Texture);
        auto& batch = list.batch();
        // 端点对齐物理像素网格（线宽不参与：法线方向保持原几何）。
        const glm::vec2 a = list.snap({x1_, y1_});
        const glm::vec2 b = list.snap({x2_, y2_});
        float dx = b.x - a.x;
        float dy = b.y - a.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-6f) return;  // 退化线段，跳过

        // 单位方向 + 垂直方向（乘以半宽）
        float ux = dx / len;
        float uy = dy / len;
        float half_w = width_ * 0.5f;
        float px = -uy * half_w;
        float py =  ux * half_w;

        glm::vec2 pa{a.x + px, a.y + py};
        glm::vec2 pb{a.x - px, a.y - py};
        glm::vec2 pc{b.x - px, b.y - py};
        glm::vec2 pd{b.x + px, b.y + py};

        uint32_t base = static_cast<uint32_t>(batch.vertices.size());

        const glm::vec2 uv = active_font_atlas() ? active_font_atlas()->white_uv() : glm::vec2{0.0f};

        // 4 个顶点，UV 随便填（用白纹理采样恒为 1）
        batch.add_vertex({pa.x, pa.y}, color_, uv);
        batch.add_vertex({pb.x, pb.y}, color_, uv);
        batch.add_vertex({pc.x, pc.y}, color_, uv);
        batch.add_vertex({pd.x, pd.y}, color_, uv);

        batch.indices.insert(batch.indices.end(), {
            base, static_cast<uint32_t>(base + 1), static_cast<uint32_t>(base + 2),
            base, static_cast<uint32_t>(base + 2), static_cast<uint32_t>(base + 3)
        });
    }

    TextureSlot texture_slot() const override { return TextureSlot::Texture; }
private:
    float x1_, y1_, x2_, y2_, width_;
    glm::vec4 color_;
};
} // namespace xel::graphics
