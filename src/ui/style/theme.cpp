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
    theme_value.checkbox_size *= metric;
    theme_value.slider_height *= metric;
    theme_value.scrollbar_width *= metric;
    theme_value.scrollbar_min_thumb *= metric;
    theme_value.scrollbar_margin *= metric;
    theme_value.scrollbar_hit_width *= metric;
    theme_value.scrollbar_fade_delay *= metric;
    theme_value.scrollbar_fade_duration *= metric;
    theme_value.inset_shadow_size *= metric;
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
    t.window_bg       = srgb_hex(0xE9ECF0);
    t.panel_bg        = srgb_hex(0xF7F8FA);
    t.panel_border    = srgb_hex(0xC9D0DA);
    t.elevated        = srgb_hex(0xFFFFFF);
    t.elevated_border = srgb_hex(0xB3BECB);
    t.splitter        = srgb_hex(0xC4CCD7);
    t.text            = srgb_hex(0x171A1F);
    t.text_disabled   = srgb_hex(0x838D9D);
    t.text_muted      = srgb_hex(0x5A6472);

    t.button_bg       = srgb_hex(0xDDE4EC);
    t.button_hover    = srgb_hex(0xCFDAE7);
    t.button_pressed  = srgb_hex(0xC4D1E1);
    t.button_disabled = srgb_hex(0xEFF2F5);
    t.accent          = srgb_hex(0x1E66D0);
    t.accent_text     = srgb_hex(0x1858B8);
    // 浅色主题的 accent 是深蓝 上面写白字才能到 4.5:1
    t.accent_on       = srgb_hex(0xFFFFFF);

    t.slider_track    = srgb_hex(0xD7DCE4);
    t.slider_handle   = srgb_hex(0x222831);
    t.track_hover     = srgb_hex(0xC4CBD6);
    // 浅色下滑块要比槽暗
    t.thumb           = srgb_hex(0x697586);
    t.thumb_hover     = srgb_hex(0x566273);

    t.text_input_bg           = srgb_hex(0xFFFFFF);
    t.text_input_border       = srgb_hex(0x8794A5);
    t.text_input_selection    = srgb_hex(0x1E66D0, 0.28f);
    t.text_input_cursor       = srgb_hex(0x171A1F);
    t.text_input_border_hover = srgb_hex(0x6E7D90);

    t.tooltip_bg      = srgb_hex(0xFFFFFF, 0.98f);
    t.row_stripe      = srgb_hex(0xEEF1F5);
    t.row_hover       = srgb_hex(0xE9EEF5);
    t.selection_bg    = srgb_hex(0xD8E7FA);
    t.inset_shadow    = {0.0f, 0.0f, 0.0f, 0.04f};

    t.success = {srgb_hex(0x1E7A3E), srgb_hex(0xE6F5EA), srgb_hex(0x77B987),
                 srgb_hex(0x237A3E), srgb_hex(0xFFFFFF)};
    t.warning = {srgb_hex(0x8A5A00), srgb_hex(0xFFF4D6), srgb_hex(0xD4A94E),
                 srgb_hex(0x9A6200), srgb_hex(0xFFFFFF)};
    t.danger = {srgb_hex(0xB4232A), srgb_hex(0xFCE8E9), srgb_hex(0xD88489),
                srgb_hex(0xB4232A), srgb_hex(0xFFFFFF)};
    return t;
}
} // namespace xel::ui
