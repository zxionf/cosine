#pragma once

#include "graphics/drawable.hpp"
#include "graphics/shapes/sdf.hpp"

#include <algorithm>

namespace xel::graphics
{

inline void append_rounded_rect(DrawList& list, glm::vec4 rect, float radius, glm::vec4 color)
{
    append_sdf_rect(list, rect, radius, color);
}

inline void append_rounded_ring(DrawList& list, glm::vec4 rect, float radius, float thickness,
                                glm::vec4 color)
{
    append_sdf_ring(list, rect, radius, thickness, color);
}

inline void append_inset_shadow(DrawList& list, glm::vec4 rect, float radius, float size,
                                glm::vec4 color)
{
    if (size <= 0.0f || color.a <= 0.0f || rect.z <= 0.0f || rect.w <= 0.0f) return;

    constexpr int layers = 4;
    for (int i = 0; i < layers; ++i) {
        const float k = static_cast<float>(i + 1) / static_cast<float>(layers);
        const float height = std::min(rect.w, size * k);
        append_sdf_rect(list, {rect.x, rect.y, rect.z, height}, radius, color);
    }
}
} // namespace xel::graphics
