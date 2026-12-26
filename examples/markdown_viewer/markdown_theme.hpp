#pragma once

#include "ui/style/theme.hpp"

#include <glm/glm.hpp>

namespace md
{
struct MarkdownPalette
{
    glm::vec4 window_bg;
    glm::vec4 header_bg;
    glm::vec4 border;
    glm::vec4 text;
    glm::vec4 heading;
    glm::vec4 muted;
    glm::vec4 accent;
    glm::vec4 link;
    glm::vec4 italic;
    glm::vec4 quote_text;
    glm::vec4 quote_bar;
    glm::vec4 code_bg;
    glm::vec4 code_border;
    glm::vec4 code_text;
    glm::vec4 inline_code_bg;
    glm::vec4 inline_code_text;
    glm::vec4 scroll_track;
    glm::vec4 thumb;
    glm::vec4 thumb_hover;
};

struct MarkdownMetrics
{
    float header_height = 44.0f;
    float max_content_width = 820.0f;
    float window_gutter = 32.0f;
    float content_top_padding = 28.0f;
    float content_bottom_padding = 56.0f;
    float body_font_size = 16.0f;
    float code_font_size = 15.0f;
    float quote_indent = 16.0f;
    float quote_bar_width = 3.0f;
    float paragraph_gap = 12.0f;
    float heading_gap = 20.0f;
    float list_item_gap = 4.0f;
    float list_bottom_gap = 10.0f;
    float code_padding = 12.0f;
    float code_line_gap = 1.0f;
    float header_font_size = 14.0f;
};

inline MarkdownPalette markdown_palette()
{
    using xel::ui::srgb_hex;
    MarkdownPalette p;
    p.window_bg = srgb_hex(0x16181C);
    p.header_bg = srgb_hex(0x1E2126);
    p.border = srgb_hex(0x3A3F48);
    p.text = srgb_hex(0xD7DAE0);
    p.heading = srgb_hex(0xF0F2F5);
    p.muted = srgb_hex(0x7C8390);
    p.accent = srgb_hex(0xD98B32);
    p.link = srgb_hex(0x6FA8FF);
    p.italic = srgb_hex(0xC8D2E4);
    p.quote_text = srgb_hex(0xAEB7C4);
    p.quote_bar = srgb_hex(0xD98B32);
    p.code_bg = srgb_hex(0x22272F);
    p.code_border = srgb_hex(0x343B46);
    p.code_text = srgb_hex(0xC9D1D9);
    p.inline_code_bg = srgb_hex(0x2C3542);
    p.inline_code_text = srgb_hex(0xE0A96D);
    p.scroll_track = srgb_hex(0x11141A, 0.72f);
    p.thumb = srgb_hex(0x4A5361);
    p.thumb_hover = srgb_hex(0x6B7789);
    return p;
}

inline MarkdownMetrics markdown_metrics()
{
    return MarkdownMetrics{};
}

inline xel::ui::Theme markdown_ui_theme()
{
    using xel::ui::FocusStyle;
    using xel::ui::ScrollbarPlacement;
    using xel::ui::ScrollbarVisibility;

    const MarkdownPalette p = markdown_palette();
    xel::ui::Theme t = xel::ui::Theme::dark();
    t = t.with_rounding(false);
    t = t.with_radius_scale(0.0f);
    t = t.with_transition_ms(0.0f);
    t.window_bg = p.window_bg;
    t.panel_bg = p.header_bg;
    t.panel_border = p.border;
    t.elevated = p.header_bg;
    t.elevated_border = p.border;
    t.splitter = p.border;
    t.text = p.text;
    t.text_muted = p.muted;
    t.text_disabled = p.code_border;
    t.accent = p.accent;
    t.accent_text = p.accent;
    t.accent_on = p.window_bg;
    t.slider_track = p.scroll_track;
    t.track_hover = p.thumb;
    t.thumb = p.thumb;
    t.thumb_hover = p.thumb_hover;
    t.row_hover = p.code_bg;
    t.selection_bg = p.inline_code_bg;
    t.text_input_bg = p.window_bg;
    t.text_input_border = p.border;
    t.text_input_selection = p.inline_code_bg;
    t.text_input_cursor = p.text;
    t.text_input_border_hover = p.accent;
    t.radius = 0.0f;
    t.radius_small = 0.0f;
    t.radius_medium = 0.0f;
    t.radius_panel = 0.0f;
    t.radius_pill = 0.0f;
    t.focus_style = FocusStyle::Border;
    t.focus_thickness = 1.0f;
    t.focus_offset = 0.0f;
    t.scrollbar_width = 8.0f;
    t.scrollbar_margin = 0.0f;
    t.scrollbar_hit_width = 12.0f;
    t.scrollbar_min_thumb = 28.0f;
    t.scrollbar_fade_delay = 0.5f;
    t.scrollbar_fade_duration = 0.2f;
    t.scrollbar_visibility = ScrollbarVisibility::Auto;
    t.scrollbar_placement = ScrollbarPlacement::Overlay;
    t.wheel_step = 48.0f;
    return t;
}
} // namespace md
