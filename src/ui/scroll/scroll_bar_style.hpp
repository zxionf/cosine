#pragma once

#include "ui/scroll/scroll_bar.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>

namespace xel::ui
{
// 主题到滚动条几何的唯一映射：宽度/边距非负 hit_width 不小于视觉宽度
inline ScrollBarStyle make_scrollbar_style(const Theme& theme)
{
    const float width = std::max(0.0f, theme.scrollbar_width);
    return ScrollBarStyle{
        .width = width,
        .min_thumb = std::max(0.0f, theme.scrollbar_min_thumb),
        .margin = std::max(0.0f, theme.scrollbar_margin),
        .hit_width = std::max(width, std::max(0.0f, theme.scrollbar_hit_width))};
}
} // namespace xel::ui
