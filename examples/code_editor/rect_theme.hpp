#pragma once

#include "ui/style/theme.hpp"

#include <glm/glm.hpp>

namespace code_editor
{
// 直角主题配色与度量：本 demo 内独立维护 不改全局主题默认值
struct RectPalette
{
    glm::vec4 window_bg;
    glm::vec4 toolbar_bg;
    glm::vec4 editor_bg;
    glm::vec4 gutter_bg;
    glm::vec4 gutter_active;
    glm::vec4 status_bg;
    glm::vec4 border;
    glm::vec4 line_active;
    glm::vec4 selection;
    glm::vec4 accent;
    glm::vec4 text;
    glm::vec4 muted;
    glm::vec4 keyword;
    glm::vec4 builtin;
    glm::vec4 string;
    glm::vec4 number;
    glm::vec4 comment;
    glm::vec4 op;
    glm::vec4 cursor;
    glm::vec4 button_bg;
    glm::vec4 button_hover;
    glm::vec4 button_pressed;
    glm::vec4 scroll_track;
    glm::vec4 thumb;
    glm::vec4 thumb_hover;
    glm::vec4 error;
};

struct RectMetrics
{
    float toolbar_height = 42.0f;
    float tab_height = 28.0f;
    float tab_width = 156.0f;
    float status_height = 26.0f;
    float code_font_size = 15.0f;
    float gutter_font_size = 12.0f;
    float toolbar_font_size = 13.0f;
    float status_font_size = 12.0f;
    float code_pad_x = 10.0f;
    float code_pad_y = 6.0f;
    float button_width = 64.0f;
    float button_height = 26.0f;
    float button_gap = 8.0f;
    float toolbar_gap = 12.0f;
    float scroll_size = 12.0f;
    float thumb_size = 8.0f;
    float min_thumb = 28.0f;
    float selection_eol_width = 6.0f;
};

inline RectPalette rect_palette()
{
    using xel::ui::srgb_hex;
    RectPalette p;
    p.window_bg = srgb_hex(0x16181C);
    p.toolbar_bg = srgb_hex(0x1E2126);
    p.editor_bg = srgb_hex(0x1B1E23);
    p.gutter_bg = srgb_hex(0x181B20);
    p.gutter_active = srgb_hex(0x242932);
    p.status_bg = srgb_hex(0x181B20);
    p.border = srgb_hex(0x3A3F48);
    p.line_active = srgb_hex(0x232830);
    p.selection = srgb_hex(0x344556);
    p.accent = srgb_hex(0xD98B32);
    p.text = srgb_hex(0xD7DAE0);
    p.muted = srgb_hex(0x7C8390);
    p.keyword = srgb_hex(0xD98B32);
    p.builtin = srgb_hex(0xB48EAD);
    p.string = srgb_hex(0x8FBF68);
    p.number = srgb_hex(0x7AA7D9);
    p.comment = srgb_hex(0x5F6B7A);
    p.op = srgb_hex(0xA9B4C4);
    p.cursor = srgb_hex(0xF0F2F5);
    p.button_bg = srgb_hex(0x252A32);
    p.button_hover = srgb_hex(0x303741);
    p.button_pressed = srgb_hex(0x1B1F25);
    p.scroll_track = srgb_hex(0x11141A, 0.72f);
    p.thumb = srgb_hex(0x4A5361);
    p.thumb_hover = srgb_hex(0x6B7789);
    p.error = srgb_hex(0xD86464);
    return p;
}

inline RectMetrics rect_metrics()
{
    return RectMetrics{};
}

inline xel::ui::Theme rect_ui_theme()
{
    using xel::ui::FocusStyle;
    using xel::ui::ScrollbarPlacement;
    using xel::ui::ScrollbarVisibility;

    const RectPalette p = rect_palette();
    xel::ui::Theme t = xel::ui::Theme::dark();
    // 直角开关连 pill 一起归零 过渡归零保证静态硬边
    t = t.with_rounding(false);
    t = t.with_radius_scale(0.0f);
    t = t.with_transition_ms(0.0f);
    t.window_bg = p.window_bg;
    t.panel_bg = p.toolbar_bg;
    t.panel_border = p.border;
    t.elevated = p.toolbar_bg;
    t.elevated_border = p.border;
    t.splitter = p.border;
    t.text = p.text;
    t.text_muted = p.muted;
    t.text_disabled = p.comment;
    t.button_bg = p.button_bg;
    t.button_hover = p.button_hover;
    t.button_pressed = p.button_pressed;
    t.button_disabled = p.gutter_bg;
    t.accent = p.accent;
    t.accent_text = p.accent;
    t.accent_on = p.window_bg;
    t.text_input_bg = p.editor_bg;
    t.text_input_border = p.border;
    t.text_input_selection = p.selection;
    t.text_input_cursor = p.cursor;
    t.text_input_border_hover = p.accent;
    t.thumb = p.thumb;
    t.thumb_hover = p.thumb_hover;
    t.row_hover = p.line_active;
    t.selection_bg = p.selection;
    t.tooltip_bg = p.toolbar_bg;
    t.slider_track = p.button_bg;
    t.track_hover = p.button_hover;
    t.radius = 0.0f;
    t.radius_small = 0.0f;
    t.radius_medium = 0.0f;
    t.radius_panel = 0.0f;
    t.radius_pill = 0.0f;
    t.focus_style = FocusStyle::Border;
    t.focus_thickness = 1.0f;
    t.focus_offset = 0.0f;
    t.scrollbar_margin = 0.0f;
    t.scrollbar_hit_width = 12.0f;
    t.scrollbar_visibility = ScrollbarVisibility::Auto;
    t.scrollbar_placement = ScrollbarPlacement::Overlay;
    return t;
}
} // namespace code_editor
