#pragma once

#include "graphics/drawable.hpp"

#include <glm/glm.hpp>

namespace xel::graphics
{
class Triangle : public Drawable
{
public:
    Triangle(float x0, float y0, float x1, float y1, float x2, float y2, glm::vec4 color)
    : p0_{x0, y0}, p1_{x1, y1}, p2_{x2, y2}, color_{color}
    {}

    void append_to(DrawList& list) const override
    {
        list.set_texture(TextureSlot::White);
        auto& batch = list.batch();
        const glm::vec2 uv = kWhiteUv;
        const glm::vec4 premultiplied = premultiply_color(color_);
        const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
        batch.add_vertex(p0_, premultiplied, uv);
        batch.add_vertex(p1_, premultiplied, uv);
        batch.add_vertex(p2_, premultiplied, uv);

        batch.indices.push_back(base);
        batch.indices.push_back(base + 1);
        batch.indices.push_back(base + 2);
    }

    TextureSlot texture_slot() const override { return TextureSlot::White; }

private:
    glm::vec2 p0_, p1_, p2_;
    glm::vec4 color_;
};

} // namespace xel::graphics
