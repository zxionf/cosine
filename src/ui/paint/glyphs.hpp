#pragma once

#include "graphics/drawable.hpp"
#include "graphics/shapes/line.hpp"
#include "ui/geom/rect.hpp"

#include <algorithm>

namespace xel::ui::paint
{
// 展开/收起箭头：两臂固定 45 度 由 Window / CollapsibleHeader / TreeView 共用。
// expanded=true 朝下 否则朝右。
inline void chevron(graphics::DrawList& list, Rect box, bool expanded, float thickness,
                    glm::vec4 color)
{
    const float cx = box.pos.x + box.size.x * 0.5f;
    const float cy = box.pos.y + box.size.y * 0.5f;
    // 半臂长：保证 |dx| == |dy| 即 45 度。
    const float arm = std::min(box.size.x, box.size.y) * 0.25f;
    const float half = arm * 0.5f;

    if (expanded) {
        graphics::Line{cx - arm, cy - half, cx, cy + half, thickness, color}.append_to(list);
        graphics::Line{cx, cy + half, cx + arm, cy - half, thickness, color}.append_to(list);
    } else {
        graphics::Line{cx - half, cy - arm, cx + half, cy, thickness, color}.append_to(list);
        graphics::Line{cx + half, cy, cx - half, cy + arm, thickness, color}.append_to(list);
    }
}
} // namespace xel::ui::paint
