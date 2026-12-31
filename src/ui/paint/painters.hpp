#pragma once

#include "graphics/shapes.hpp"
#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/geom/rect.hpp"
#include "ui/style/theme.hpp"

#include <string_view>

namespace xel::ui::paint
{
// 轻量浮层投影：无 SDF blur 时用多层外扩圆角矩形近似 只在窗口/菜单/对话框外侧绘制
inline void shadow(graphics::DrawList& list, Rect bounds, float radius, const Theme& theme)
{
    if (theme.shadow_color.a <= 0.0f) return;
    constexpr int kLayers = 3;
    for (int i = kLayers; i >= 1; --i) {
        const float k = static_cast<float>(i) / static_cast<float>(kLayers);
        const float grow = theme.shadow_spread * k;
        const glm::vec4 layer{bounds.pos.x - grow,
                              bounds.pos.y - grow * 0.35f + theme.shadow_offset_y,
                              bounds.size.x + grow * 2.0f,
                              bounds.size.y + grow * 2.0f};
        const float alpha = theme.shadow_color.a * (0.22f + 0.18f * (1.0f - k));
        glm::vec4 color = theme.shadow_color;
        color.a = alpha;
        graphics::draw_rounded_rect(list, layer, radius + grow, color);
    }
}

inline void box(graphics::DrawList& list, Rect bounds, const BoxStyle& style, float radius)
{
    const glm::vec4 rect{bounds.pos.x, bounds.pos.y, bounds.size.x, bounds.size.y};
    graphics::ShapeStyle shape = graphics::smooth_style();
    shape.snap_physical = true;
    shape.fill = style.fill;
    shape.stroke = style.border;
    shape.stroke_width = style.border_width;
    shape.stroke_align = graphics::StrokeAlign::Inside;
    graphics::draw_rounded_rect(list, rect, radius, shape);
}

// 焦点环 ring / border 两种风格由主题的 focus_style 决定
// 传 visible = 控件的 focus_visible()：本函数不查焦点策略 只管画
inline void focus_ring(graphics::DrawList& list, Rect bounds, float radius, const Theme& theme,
                       bool visible)
{
    if (!visible) return;
    const float thickness = theme.focus_thickness;
    const glm::vec4 rect{bounds.pos.x, bounds.pos.y, bounds.size.x, bounds.size.y};
    if (theme.focus_style == FocusStyle::Border) {
        graphics::ShapeStyle style = graphics::pixel_style();
        style.stroke = theme.accent;
        style.stroke_width = thickness;
        style.stroke_align = graphics::StrokeAlign::Inside;
        graphics::draw_frame(list, rect, 0.0f, style);
        return;
    }
    const float offset = theme.focus_offset;
    graphics::ShapeStyle style = graphics::smooth_style();
    style.snap_physical = true;
    style.stroke = theme.accent;
    style.stroke_width = thickness;
    style.stroke_align = graphics::StrokeAlign::Inside;
    graphics::draw_frame(list,
                         {rect.x - offset, rect.y - offset, rect.z + offset * 2.0f,
                          rect.w + offset * 2.0f},
                         radius + offset, style);
}

// 「框 + 边框 + 焦点环」这一套（Button / Checkbox 框体 / Radio / Dropdown 框都用它）
inline void box_with_focus(graphics::DrawList& list, Rect bounds, const BoxStyle& style, float radius,
                           const Theme& theme, bool focus_visible)
{
    box(list, bounds, style, radius);
    focus_ring(list, bounds, radius, theme, focus_visible);
}

// 文本尺寸（无图集时按 0.5 字宽估算 与 Label 的降级口径一致）
inline glm::vec2 text_size(graphics::FontAtlas* atlas, std::string_view text, float size)
{
    if (atlas != nullptr) return atlas->measure(text, size);
    return {static_cast<float>(text.size()) * size * 0.5f, size};
}

// 单行文本在 bounds 内水平 + 垂直居中 返回实际绘制位置（调试/命中复用）
inline glm::vec2 centered_text(graphics::DrawList& list, Rect bounds, std::string_view text,
                               const BoxStyle& style, graphics::FontAtlas* atlas)
{
    if (atlas == nullptr || text.empty()) return bounds.pos;
    const glm::vec2 size = atlas->measure(text, style.text_size);
    const glm::vec2 pos{bounds.pos.x + (bounds.size.x - size.x) * 0.5f,
                        bounds.pos.y + (bounds.size.y - size.y) * 0.5f};
    atlas->append_text(list, pos.x, pos.y, style.text_size, text, style.text);
    return pos;
}

// 调试包围盒：控件矩形描边（绿色 = 普通 洋红 = debug 标记）
inline void debug_box(graphics::DrawList& list, Rect bounds, bool marked)
{
    const glm::vec4 color = marked ? glm::vec4{1, 0, 1, 1} : glm::vec4{0, 1, 0, 1};
    graphics::ShapeStyle style = graphics::fixed_style(1.0f);
    style.stroke = color;
    style.stroke_width = 1.0f;
    style.stroke_align = graphics::StrokeAlign::Inside;
    graphics::draw_frame(list,
                         {bounds.pos.x, bounds.pos.y, bounds.size.x, bounds.size.y},
                         0.0f, style);
}
} // namespace xel::ui::paint
