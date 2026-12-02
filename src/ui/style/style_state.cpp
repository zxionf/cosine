#include "ui/style/style_state.hpp"

namespace xel::ui
{
BoxStyle StyleState::visual_style(const Theme& theme, std::uint64_t theme_revision,
                                  StyleRole role, ControlState state,
                                  float transition_seconds) const
{
    // 主题变化（切换主题/圆角/密度/过渡时长）：所有槽重建，不做过渡。
    if (transition_.revision != theme_revision) {
        for (auto& slot : transition_.slots) slot = StyleSlot{};
        transition_.revision = theme_revision;
    }

    StyleSlot& slot = transition_.slot(role);
    const auto style_of = [&](ControlState s) { return theme.style(role, s); };

    // 首次使用：吸附到目标状态（不做淡入）。
    if (!slot.started) {
        slot.from = state;
        slot.to = state;
        slot.started = true;
        slot.reversing = false;
        slot.progress = 1.0f;
        return style_of(state);
    }
    if (slot.to != state) {
        const bool back_to_from = slot.from == state && slot.progress < 1.0f;
        if (back_to_from) {
            // 反向：保持 from/to 不变，只把进度往回走 → 中途反向不跳变。
            slot.reversing = true;
        } else {
            // 走向新目标：起点取上一个目标状态（见 widget_style.hpp 的近似说明）。
            slot.from = slot.to;
            slot.to = state;
            slot.reversing = false;
            slot.progress = transition_seconds <= 0.0f ? 1.0f : 0.0f;
        }
    } else if (slot.reversing) {
        // 反向途中目标又变回 to：继续正向走。
        slot.reversing = false;
    }
    return lerp_style(style_of(slot.from), style_of(slot.to), ease_out_quad(slot.progress));
}

void StyleState::advance(float dt, float transition_seconds)
{
    for (auto& slot : transition_.slots) {
        if (!slot.started || slot.progress >= 1.0f) continue;
        if (transition_seconds <= 0.0f) {
            slot.progress = 1.0f;
        } else if (slot.reversing) {
            slot.progress = std::max(0.0f, slot.progress - dt / transition_seconds);
            if (slot.progress <= 0.0f) {
                // 回到起点：settle 成 from == to == from，后续按普通状态处理。
                slot.to = slot.from;
                slot.reversing = false;
                slot.progress = 1.0f;
            }
        } else {
            slot.progress = std::min(1.0f, slot.progress + dt / transition_seconds);
        }
    }
}
} // namespace xel::ui
