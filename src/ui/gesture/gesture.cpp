#include "ui/gesture/gesture.hpp"

#include <cmath>

namespace xel::ui::gesture
{
bool DoubleClick::register_click(Target target, glm::vec2 pos, int button, float now,
                                 const Thresholds& thresholds)
{
    const bool same_target = last_.valid && last_.target.valid() &&
                             last_.target.node == target.node;
    const bool within_time = same_target && thresholds.double_click_ms > 0.0f &&
                             (now - last_.time) * 1000.0f <= thresholds.double_click_ms;
    const bool within_slop = within_time &&
                             glm::length(pos - last_.pos) <= thresholds.double_click_slop;
    const bool same_button = last_.button == button;

    if (same_target && within_time && within_slop && same_button) {
        last_ = Record{};
        return true;
    }

    last_ = Record{};
    last_.target = target;
    last_.pos = pos;
    last_.button = button;
    last_.time = now;
    last_.valid = true;
    return false;
}

void LongPress::begin(Target target, glm::vec2 pos, int button, float now)
{
    target_ = target;
    pos_ = pos;
    button_ = button;
    time_ = now;
    active_ = true;
    fired_ = false;
}

void LongPress::cancel()
{
    active_ = false;
}

bool LongPress::update(float now, glm::vec2 pointer_pos, const Thresholds& thresholds)
{
    if (!active_ || fired_) return false;
    if (thresholds.long_press_ms <= 0.0f) return false;
    if (!target_.valid()) {
        active_ = false;
        return false;
    }
    // 指针移出目标就取消，避免拖动时误触。
    if (!target_->bounds().contains(pointer_pos)) {
        active_ = false;
        return false;
    }
    if ((now - time_) * 1000.0f < thresholds.long_press_ms) return false;

    fired_ = true;
    return true;
}

void PressSession::begin(Target target, glm::vec2 pos, int button, float now)
{
    pressed_ = target;
    long_press_.begin(target, pos, button, now);
}

Target PressSession::end()
{
    Target pressed = pressed_;
    pressed_.clear();
    long_press_.cancel();
    return pressed;
}

void PressSession::clear()
{
    pressed_.clear();
    long_press_.cancel();
}
} // namespace xel::ui::gesture
