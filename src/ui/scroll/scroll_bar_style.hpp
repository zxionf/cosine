#pragma once

#include "ui/scroll/scroll_bar.hpp"
#include "ui/style/theme.hpp"

namespace xel::ui
{
// 主题到滚动条几何的唯一映射 避免 ScrollView / ListView 各写一套
inline ScrollBarStyle make_scrollbar_style(const Theme& theme)
{
    return ScrollBarStyle{.width = theme.scrollbar_width,
                          .min_thumb = theme.scrollbar_min_thumb,
                          .margin = theme.scrollbar_margin,
                          .hit_width = theme.scrollbar_hit_width};
}
} // namespace xel::ui
