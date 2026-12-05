#include "theme_builder.hpp"

#include <algorithm>

namespace xel::editor
{
ui::Theme build_theme(const EditorSettings& settings)
{
    const float transition_ms = settings.transition == 0 ? 0.0f
        : settings.transition == 1                        ? 120.0f
        : settings.transition == 2                        ? 240.0f
                                                          : settings.transition_custom_ms;

    ui::FocusPolicy focus = ui::FocusPolicy::Always;
    if (settings.focus_policy == 0) focus = ui::FocusPolicy::Keyboard;
    else if (settings.focus_policy == 2) focus = ui::FocusPolicy::Never;

    ui::Theme base = settings.light_theme ? ui::Theme::light() : ui::Theme::dark();
    base = base.with_rounding(settings.rounded_style)
               .with_radius_scale(settings.rounded_style ? 1.0f : 0.0f)
               .with_focus_policy(focus)
               .with_transition_ms(transition_ms);

    // 密度只走 with_density（单一机制），字号最后覆盖，避免双重缩放。
    const ui::Density density = settings.density == 0 ? ui::Density::Compact
        : settings.density == 2                        ? ui::Density::Spacious
                                                       : ui::Density::Normal;

    ui::Theme theme = base.with_density(density);
    const float text_size = settings.ui_text_size;
    theme.text_size = text_size;
    theme.small_text_size = text_size * 0.75f;
    theme.heading_text_size = text_size * 1.333f;
    theme.scroll_mode = static_cast<ui::ScrollMode>(std::clamp(settings.scroll_mode, 0, 2));
    theme.pixel_snap = settings.pixel_snap;
    return theme;
}
} // namespace xel::editor
