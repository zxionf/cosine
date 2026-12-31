#include "ui/style/theme.hpp"

namespace xel::ui
{
Theme Theme::with_density(Density target) const
{
    Theme theme_value = *this;
    const float metric = density_metric_factor(target) / density_metric_factor(density);
    const float text_scale = density_text_factor(target) / density_text_factor(density);
    theme_value.density = target;

    theme_value.padding *= metric;
    theme_value.spacing *= metric;
    theme_value.page_gutter *= metric;
    theme_value.section_gap *= metric;
    theme_value.card_padding *= metric;
    theme_value.control_gap *= metric;
    theme_value.wheel_step *= metric;
    theme_value.control_height *= metric;
    theme_value.row_height *= metric;
    theme_value.panel_header_height *= metric;
    theme_value.toolbar_height *= metric;
    theme_value.status_height *= metric;
    theme_value.property_row_height *= metric;
    theme_value.window_title_height *= metric;
    theme_value.checkbox_size *= metric;
    theme_value.slider_height *= metric;
    theme_value.scrollbar_width *= metric;
    theme_value.scrollbar_min_thumb *= metric;
    theme_value.scrollbar_margin *= metric;
    theme_value.scrollbar_hit_width *= metric;
    theme_value.scrollbar_fade_delay *= metric;
    theme_value.scrollbar_fade_duration *= metric;
    theme_value.inset_shadow_size *= metric;
    theme_value.shadow_offset_y *= metric;
    theme_value.shadow_spread *= metric;
    theme_value.dialog_margin *= metric;
    theme_value.splitter_handle *= metric;
    theme_value.section_inset *= metric;

    theme_value.text_size *= text_scale;
    theme_value.small_text_size *= text_scale;
    theme_value.heading_text_size *= text_scale;
    theme_value.radius *= text_scale;
    theme_value.radius_small *= text_scale;
    theme_value.radius_medium *= text_scale;
    theme_value.radius_panel *= text_scale;
    theme_value.radius_pill *= text_scale;
    return theme_value;
}

Theme Theme::with_radius_scale(float scale) const
{
    Theme theme_value = *this;
    const float k = scale < 0.0f ? 0.0f : scale;
    theme_value.radius *= k;
    theme_value.radius_small *= k;
    theme_value.radius_medium *= k;
    theme_value.radius_panel *= k;
    // pill 是「足够大 + clamp 到短边一半」的语义值：保持大值 只在 0 时变成直角
    if (k <= 0.0f) theme_value.radius_pill = 0.0f;
    return theme_value;
}

Theme Theme::with_transition_ms(float ms) const
{
    Theme theme_value = *this;
    theme_value.transition_ms = ms < 0.0f ? 0.0f : ms;
    return theme_value;
}

Theme Theme::with_focus_policy(FocusPolicy policy) const
{
    Theme theme_value = *this;
    theme_value.focus_policy = policy;
    return theme_value;
}

Theme Theme::with_rounding(bool rounded) const
{
    Theme theme_value = *this;
    if (rounded) {
        theme_value.focus_style = FocusStyle::Outline;
        return theme_value;
    }
    theme_value.radius = 0.0f;
    theme_value.radius_small = 0.0f;
    theme_value.radius_medium = 0.0f;
    theme_value.radius_panel = 0.0f;
    theme_value.radius_pill = 0.0f;
    // 内阴影属于圆角视觉的一部分：classic 完全回到旧观感
    theme_value.inset_shadow_size = 0.0f;
    theme_value.focus_style = FocusStyle::Border;
    return theme_value;
}

Theme Theme::light()
{
    Theme t;
    t.name = "light";

    // 浅色主题 越浮起越亮 window < panel < elevated
    t.window_bg       = srgb_hex(0xE9EAEC);
    t.panel_bg        = srgb_hex(0xF6F6F6);
    t.panel_border    = srgb_hex(0xD0D2D6);
    t.elevated        = srgb_hex(0xFFFFFF);
    t.elevated_border = srgb_hex(0xB7BBC0);
    t.chrome_bg       = srgb_hex(0xECEEF0);
    t.splitter        = srgb_hex(0xCFD1D5);
    t.text            = srgb_hex(0x1B1C1E);
    t.text_disabled   = srgb_hex(0x8A8C90);
    t.text_muted      = srgb_hex(0x626469);

    t.button_bg       = srgb_hex(0xE1E4E7);
    t.button_hover    = srgb_hex(0xCCD1D6);
    // 浅色下按下态压暗 与深色相反 避免融进 panel_bg
    t.button_pressed  = srgb_hex(0xB8BEC5);
    t.button_disabled = srgb_hex(0xEBEDEF);
    t.accent          = srgb_hex(0x2C5FAE);
    t.accent_text     = srgb_hex(0x2A538E);
    // 浅色主题的 accent 是深蓝 上面写白字才能到 4.5:1
    t.accent_on       = srgb_hex(0xFFFFFF);

    t.slider_track    = srgb_hex(0xD2D5D9);
    t.slider_handle   = srgb_hex(0x2A2C30);
    t.track_hover     = srgb_hex(0xBFC3C8);
    // 浅色下滑块要比槽暗
    t.thumb           = srgb_hex(0x666A70);
    t.thumb_hover     = srgb_hex(0x505459);

    t.text_input_bg           = srgb_hex(0xFFFFFF);
    t.text_input_border       = srgb_hex(0x9EA3AA);
    t.text_input_selection    = srgb_hex(0x2C5FAE, 0.22f);
    t.text_input_cursor       = srgb_hex(0x1B1C1E);
    t.text_input_border_hover = srgb_hex(0x6F747C);

    t.tooltip_bg      = srgb_hex(0xFFFFFF, 0.98f);
    t.row_stripe      = srgb_hex(0xEFF0F2);
    t.row_hover       = srgb_hex(0xE1E4E7);
    t.selection_bg    = srgb_hex(0xC9DCF2);
    t.inset_shadow    = {0.0f, 0.0f, 0.0f, 0.03f};
    t.shadow_color    = {0.0f, 0.0f, 0.0f, 0.14f};

    t.success = {srgb_hex(0x2B6B40), srgb_hex(0xE8F2EB), srgb_hex(0x9CC0A8),
                 srgb_hex(0x2E6B43), srgb_hex(0xFFFFFF)};
    t.warning = {srgb_hex(0x765A1E), srgb_hex(0xF7F0E2), srgb_hex(0xCCB480),
                 srgb_hex(0x8A6526), srgb_hex(0xFFFFFF)};
    t.danger = {srgb_hex(0x8F2F35), srgb_hex(0xF5E7E8), srgb_hex(0xCC9A9E),
                srgb_hex(0x8F3036), srgb_hex(0xFFFFFF)};
    return t;
}
} // namespace xel::ui
