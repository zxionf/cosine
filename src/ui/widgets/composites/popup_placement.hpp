#pragma once

#include "ui/geom/rect.hpp"

#include <algorithm>
#include <glm/glm.hpp>

namespace xel::ui::detail
{
// 浮层定位：优先放在锚点下方 放不下就翻到上方 最后夹在 viewport 内。
// size 是期望尺寸 返回值可能更矮 调用方据此启用内部滚动。
inline Rect place_popup(Rect anchor, glm::vec2 size, glm::vec2 viewport, float gap, float margin)
{
    const float max_w = std::max(0.0f, viewport.x - margin * 2.0f);
    const float width = std::min(size.x, max_w);
    const float x = std::clamp(anchor.pos.x, margin,
                               std::max(margin, viewport.x - margin - width));

    const float below = anchor.pos.y + anchor.size.y + gap;
    const float room_below = std::max(0.0f, viewport.y - margin - below);
    const float room_above = std::max(0.0f, anchor.pos.y - gap - margin);
    const bool below_fits = room_below >= size.y;
    const bool above_fits = room_above >= size.y;
    const bool use_below = below_fits || (!above_fits && room_below >= room_above);

    const float height = std::min(size.y, use_below ? room_below : room_above);
    float y = use_below ? below : anchor.pos.y - gap - height;
    y = std::clamp(y, margin, std::max(margin, viewport.y - margin - height));

    return {{x, y}, {width, height}};
}
} // namespace xel::ui::detail
