#pragma once

#include "ui/geom/rect.hpp"

#include <algorithm>
#include <glm/glm.hpp>

namespace xel::ui::detail
{
// 浮层定位：优先放在锚点下方 放不下就翻到上方 最后夹在 viewport 内
// size 是期望尺寸 返回值可能更矮 调用方据此启用内部滚动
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

// 光标锚定浮层：优先放在光标右下 放不下就翻到左上
// 翻转带 hysteresis：翻转后光标要回退一段距离才翻回来 否则卡在边界上会每帧横跳
// flip_x / flip_y 记录上一帧的翻转状态 由调用方跨帧保存
// cursor 与 viewport 必须在同一坐标系（UISystem 保证 root 在原点）
inline Rect place_popup_at(glm::vec2 cursor, glm::vec2 size, Rect viewport,
                           glm::vec2 offset, float margin, bool& flip_x, bool& flip_y,
                           float hysteresis = 12.0f)
{
    const float width = std::min(size.x, std::max(0.0f, viewport.size.x - margin * 2.0f));
    const float height = std::min(size.y, std::max(0.0f, viewport.size.y - margin * 2.0f));
    const float right = viewport.pos.x + viewport.size.x - margin;
    const float bottom = viewport.pos.y + viewport.size.y - margin;

    // 越过右边界就翻 回到边界内 hysteresis 以后才翻回来
    const float over_x = cursor.x + offset.x + width - right;
    if (over_x > 0.0f) {
        flip_x = true;
    } else if (over_x < -hysteresis && cursor.x - offset.x - width >= viewport.pos.x + margin) {
        flip_x = false;
    }

    const float over_y = cursor.y + offset.y + height - bottom;
    if (over_y > 0.0f) {
        flip_y = true;
    } else if (over_y < -hysteresis && cursor.y - offset.y - height >= viewport.pos.y + margin) {
        flip_y = false;
    }

    const float x = flip_x ? cursor.x - offset.x - width : cursor.x + offset.x;
    const float y = flip_y ? cursor.y - offset.y - height : cursor.y + offset.y;
    return {{std::clamp(x, viewport.pos.x + margin,
                        std::max(viewport.pos.x + margin, right - width)),
             std::clamp(y, viewport.pos.y + margin,
                        std::max(viewport.pos.y + margin, bottom - height))},
            {width, height}};
}
} // namespace xel::ui::detail
