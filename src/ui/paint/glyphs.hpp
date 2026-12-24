#pragma once

#include "graphics/shapes.hpp"
#include "ui/geom/rect.hpp"

#include <algorithm>

namespace xel::ui::paint
{
// 展开/收起箭头 两臂 45 度 Window / CollapsibleHeader / TreeView 共用
// expanded=true 朝下 否则朝右
inline graphics::ShapeStyle glyph_style(glm::vec4 color)
{
    graphics::ShapeStyle style = graphics::smooth_style();
    style.fill = color;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    style.snap_physical = false;
    return style;
}

inline void triangle(graphics::DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec2 c,
                     glm::vec4 color)
{
    graphics::draw_triangle(list, a, b, c, glyph_style(color));
}

inline void diamond(graphics::DrawList& list, glm::vec2 center, float radius, glm::vec4 color)
{
    graphics::draw_diamond(list, center, radius, glyph_style(color));
}

inline void chevron(graphics::DrawList& list, Rect box, bool expanded, float thickness,
                    glm::vec4 color)
{
    const float cx = box.pos.x + box.size.x * 0.5f;
    const float cy = box.pos.y + box.size.y * 0.5f;
    // 半臂长 保证 |dx| == |dy| 即 45 度
    const float arm = std::min(box.size.x, box.size.y) * 0.25f;
    const float half = arm * 0.5f;

    graphics::ShapeStyle style = graphics::smooth_style();
    style.stroke = color;
    style.stroke_width = thickness;
    style.cap = graphics::LineCap::Butt;
    style.join = graphics::LineJoin::Miter;
    if (expanded) {
        const glm::vec2 points[3] = {{cx - arm, cy - half}, {cx, cy + half}, {cx + arm, cy - half}};
        graphics::draw_polyline(list, points, 3, style);
    } else {
        const glm::vec2 points[3] = {{cx - half, cy - arm}, {cx + half, cy}, {cx - half, cy + arm}};
        graphics::draw_polyline(list, points, 3, style);
    }
}
} // namespace xel::ui::paint
