#pragma once

#include "graphics/drawable.hpp"

#include <algorithm>

namespace xel::graphics
{
inline void append_sdf_rect(DrawList& list, glm::vec4 rect_in, float radius, glm::vec4 color)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;

    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    list.set_texture(TextureSlot::White); // 纯色：不采样纹理 与 Rectangle 同槽以合批
    const glm::vec4 premultiplied = premultiply_color(color);

    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Rect);
    const glm::vec2 corners[4] = {
        {-half.x, -half.y},
        { half.x, -half.y},
        { half.x,  half.y},
        {-half.x,  half.y},
    };
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(center + corner, premultiplied, corner, half, {r, 0.0f}, kind);
    }
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}

inline void append_sdf_ring(DrawList& list, glm::vec4 rect_in, float radius, float thickness,
                            glm::vec4 color)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const float t = std::clamp(thickness, 0.0f, std::min(half.x, half.y));
    if (t <= 0.0f) return;
    list.set_texture(TextureSlot::White); // 同 append_sdf_rect：纯色 走白纹理槽
    const glm::vec4 premultiplied = premultiply_color(color);

    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Ring);
    const glm::vec2 corners[4] = {
        {-half.x, -half.y},
        { half.x, -half.y},
        { half.x,  half.y},
        {-half.x,  half.y},
    };
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(center + corner, premultiplied, corner, half, {r, t}, kind);
    }
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}

inline void append_sdf_icon(DrawList& list, int image_slot_index, glm::vec4 uv, glm::vec4 rect_in,
                            glm::vec4 color, float px_range = 0.0f, float outline_px = 0.0f)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;
    if (image_slot_index < 0 || image_slot_index >= static_cast<int>(kMaxImageSlots)) return;
    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    list.set_texture_slot(image_slot(static_cast<uint32_t>(image_slot_index)));
    const glm::vec4 premultiplied = premultiply_color(color);

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Atlas);
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    // extra = (px_range, outline_px)：shader 用前者把 A 通道换成像素距离
    const glm::vec2 sdf_extra{px_range, std::max(outline_px, 0.0f)};

    batch.add_vertex({rect.x, rect.y}, premultiplied, {uv.x, uv.y}, half, sdf_extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y}, premultiplied, {uv.z, uv.y}, half, sdf_extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y + rect.w}, premultiplied, {uv.z, uv.w}, half, sdf_extra, kind);
    batch.add_vertex({rect.x, rect.y + rect.w}, premultiplied, {uv.x, uv.w}, half, sdf_extra, kind);
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}
} // namespace xel::graphics
