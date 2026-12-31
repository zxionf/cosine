#include "ui/widgets/containers/scroll_view.hpp"

#include "graphics/shapes.hpp"
#include "ui/geom/layout_metrics.hpp"
#include "ui/layout/layout_utils.hpp"
#include "ui/scroll/scroll_bar_style.hpp"

#include <algorithm>
#include <cmath>

namespace xel::ui
{
ScrollView::ScrollView()
{
    // 双轴 fill：视口总是占据父级给的空间（内容超出时由内部滚动）
    set_fill(true, true);
    scroll_.set_steps(scroll_speed_, line_step_);
    scroll_x_.set_steps(scroll_speed_, line_step_);
}

void ScrollView::set_scrollbar_visibility(ScrollbarVisibility mode)
{
    if (visibility_mode_ == mode) return;
    visibility_override_ = true;
    visibility_mode_ = mode;
    if (mode == ScrollbarVisibility::Never) {
        scrollbar_alpha_ = 0.0f;
    } else if (mode == ScrollbarVisibility::OnFocus) {
        scrollbar_alpha_ = (is_focused() || has_focus_within()) ? 1.0f : 0.0f;
    } else if (mode == ScrollbarVisibility::Always) {
        scrollbar_alpha_ = 1.0f;
    }
    scrollbar_timer_started_ = false;
    mark_layout_dirty();
}

void ScrollView::set_content(std::unique_ptr<Node> c)
{
    clear_children();
    content_ = nullptr;
    if (c) {
        content_ = c.get();
        adopt(std::move(c));
    }
    if (content_observer_) content_observer_(content_);
    mark_layout_dirty();
}

glm::vec2 ScrollView::content_constraints(glm::vec2 constraints) const
{
    switch (axis_) {
        case Axis::Vertical:   return {constraints.x, kUnbounded};
        case Axis::Horizontal: return {kUnbounded, constraints.y};
        case Axis::Both:       return {kUnbounded, kUnbounded};
    }
    return constraints;
}

void ScrollView::sync_theme()
{
    const auto& t = ui_theme();
    if (!scroll_mode_override_) {
        scroll_mode_ = t.scroll_mode;
        scroll_.set_mode(scroll_mode_);
        scroll_x_.set_mode(scroll_mode_);
    }
    if (!visibility_override_) visibility_mode_ = t.scrollbar_visibility;
    if (!placement_override_) placement_ = t.scrollbar_placement;
    if (!fade_override_) {
        fade_delay_ = std::max(0.0f, t.scrollbar_fade_delay);
        fade_duration_ = std::max(0.0f, t.scrollbar_fade_duration);
    }
    // 主题的 wheel_step 是 Smooth 与 Line 的共同默认；显式覆盖各自优先
    const float smooth_step = scroll_speed_override_ ? scroll_speed_ : t.wheel_step;
    const float line = line_step_override_ ? line_step_ : t.wheel_step;
    scroll_.set_steps(smooth_step, line);
    scroll_x_.set_steps(smooth_step, line);
}

void ScrollView::update_metrics(glm::vec2 outer)
{
    const ScrollBarStyle style = scrollbar_style();
    const float bar = style.width + style.margin;

    viewport_ = outer;
    content_size_ = content_ ? Node::measure_child(*content_, content_constraints(viewport_))
                             : glm::vec2{};
    needed_v_ = false;
    needed_h_ = false;
    if (!content_) {
        scroll_.set_range(0.0f, 0.0f);
        scroll_x_.set_range(0.0f, 0.0f);
        return;
    }

    const bool allow_v = axis_ == Axis::Vertical || axis_ == Axis::Both;
    const bool allow_h = axis_ == Axis::Horizontal || axis_ == Axis::Both;
    bool need_v = allow_v && content_size_.y > viewport_.y + 0.5f;
    bool need_h = allow_h && content_size_.x > viewport_.x + 0.5f;

    const bool reserve_mode = placement_ == ScrollbarPlacement::Reserve;
    const bool reserve_v = allow_v && (stable_gutter_ || (reserve_mode && need_v));
    const bool reserve_h = allow_h && (stable_gutter_ || (reserve_mode && need_h));
    if (reserve_v || reserve_h) {
        glm::vec2 reduced = outer;
        if (reserve_v) reduced.x = std::max(1.0f, reduced.x - bar);
        if (reserve_h) reduced.y = std::max(1.0f, reduced.y - bar);
        viewport_ = reduced;
        content_size_ = Node::measure_child(*content_, content_constraints(viewport_));
        need_v = allow_v && content_size_.y > viewport_.y + 0.5f;
        need_h = allow_h && content_size_.x > viewport_.x + 0.5f;
    }

    needed_v_ = need_v;
    needed_h_ = need_h;

    scroll_.set_range(needed_v_ ? viewport_.y : content_size_.y, content_size_.y);
    scroll_x_.set_range(needed_h_ ? viewport_.x : content_size_.x, content_size_.x);

    if (!scrollbar_timer_started_) {
        scrollbar_timer_started_ = true;
        scrollbar_idle_ = -fade_delay_;
        if (visibility_mode_ == ScrollbarVisibility::OnFocus &&
            !(is_focused() || has_focus_within())) {
            scrollbar_alpha_ = 0.0f;
        }
    }
}

bool ScrollView::scrollbar_needed(bool vertical) const
{
    return vertical ? needed_v_ : needed_h_;
}

bool ScrollView::scrollbar_visible(bool vertical) const
{
    if (!scrollbar_needed(vertical) || visibility_mode_ == ScrollbarVisibility::Never) return false;
    return scrollbar_alpha_ > 0.001f;
}

float ScrollView::reserved_scrollbar_extent(bool vertical) const
{
    const bool allow = vertical ? (axis_ == Axis::Vertical || axis_ == Axis::Both)
                                : (axis_ == Axis::Horizontal || axis_ == Axis::Both);
    if (!allow) return 0.0f;
    const bool reserve = stable_gutter_ ||
                         (placement_ == ScrollbarPlacement::Reserve &&
                          scrollbar_needed(vertical));
    if (!reserve) return 0.0f;
    const ScrollBarStyle style = scrollbar_style();
    return style.width + style.margin;
}

float ScrollView::max_scroll(bool vertical) const
{
    return vertical ? scroll_.max_offset() : scroll_x_.max_offset();
}

void ScrollView::set_scroll_offset(glm::vec2 offset)
{
    scroll_x_.jump_to(offset.x);
    scroll_.jump_to(offset.y);
    place_content();
    note_scroll_activity();
    mark_layout_dirty();
}

ScrollBarStyle ScrollView::scrollbar_style() const
{
    return make_scrollbar_style(ui_theme());
}

ScrollBarGeometry ScrollView::scrollbar_geometry(bool vertical) const
{
    const ScrollState& state = vertical ? scroll_ : scroll_x_;
    return ScrollBarGeometry::resolve(bounds_,
                                      vertical ? viewport_.y : viewport_.x,
                                      vertical ? content_size_.y : content_size_.x,
                                      state.offset(), state.max_offset(), vertical,
                                      vertical ? needed_h_ : needed_v_, scrollbar_style());
}

Rect ScrollView::scrollbar_track_rect(bool vertical) const
{
    return scrollbar_geometry(vertical).track;
}

Rect ScrollView::scrollbar_thumb_rect(bool vertical) const
{
    return scrollbar_geometry(vertical).thumb;
}

Rect ScrollView::scrollbar_hit_rect(bool vertical) const
{
    return scrollbar_geometry(vertical).hit_track;
}

bool ScrollView::scrollbar_hit_allowed() const
{
    if (visibility_mode_ == ScrollbarVisibility::Never) return false;
    if (!needed_v_ && !needed_h_) return false;
    if (visibility_mode_ == ScrollbarVisibility::OnFocus) {
        return is_focused() || has_focus_within() || scrollbar_alpha_ > 0.001f;
    }
    return true;
}

bool ScrollView::scrollbar_interactive(bool vertical) const
{
    if (!scrollbar_needed(vertical) || visibility_mode_ == ScrollbarVisibility::Never) return false;
    if (visibility_mode_ == ScrollbarVisibility::OnFocus) {
        return is_focused() || has_focus_within() || scrollbar_alpha_ > 0.001f;
    }
    return true;
}

bool ScrollView::thumb_hit(const ScrollBarGeometry& geometry, bool vertical, glm::vec2 pos) const
{
    const Rect& hit = geometry.hit_track;
    const Rect& thumb = geometry.thumb;
    if (vertical) {
        return pos.x >= hit.pos.x && pos.x <= hit.pos.x + hit.size.x &&
               pos.y >= thumb.pos.y && pos.y <= thumb.pos.y + thumb.size.y;
    }
    return pos.y >= hit.pos.y && pos.y <= hit.pos.y + hit.size.y &&
           pos.x >= thumb.pos.x && pos.x <= thumb.pos.x + thumb.size.x;
}

bool ScrollView::hit_test_priority(glm::vec2 pos) const
{
    if (!scrollbar_hit_allowed()) return false;
    for (bool vertical : {true, false}) {
        if (!scrollbar_interactive(vertical)) continue;
        if (scrollbar_geometry(vertical).hit_track.contains(pos)) return true;
    }
    return false;
}

glm::vec2 ScrollView::measure_content(glm::vec2 viewport)
{
    sync_theme();
    update_metrics(viewport);
    return content_size_;
}

glm::vec2 ScrollView::measure(glm::vec2 constraints)
{
    sync_theme();
    update_metrics(constraints);
    // 报“自然尺寸”（内容尺寸）；双轴 fill 由 measure_child 在布置前覆成可用尺寸
    return content_size_;
}

void ScrollView::place_content()
{
    if (!content_) return;
    layout::arrange_child_if_needed(*content_, {
        {bounds_.pos.x - scroll_x_.snapped_offset(),
         bounds_.pos.y - scroll_.snapped_offset()},
        content_size_
    });
}

void ScrollView::arrange(Rect slot)
{
    sync_theme();
    set_geometry(slot);
    update_metrics(slot.size);
    place_content();
}

void ScrollView::note_scroll_activity()
{
    if (visibility_mode_ == ScrollbarVisibility::Never) return;
    scrollbar_idle_ = -fade_delay_;
    scrollbar_timer_started_ = true;
    if (visibility_mode_ == ScrollbarVisibility::Auto) scrollbar_alpha_ = 1.0f;
}

bool ScrollView::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds().contains(pos)) return false;
    sync_theme();

    bool changed = false;
    if (axis_ == Axis::Vertical || axis_ == Axis::Both) {
        changed = scroll_.wheel(-delta.y) || changed;
    }
    if (axis_ == Axis::Horizontal || axis_ == Axis::Both) {
        changed = scroll_x_.wheel(-delta.x) || changed;
    }

    if (changed) {
        note_scroll_activity();
        if (scroll_mode_ == ScrollMode::Line) {
            place_content();
        }
    }
    return changed;
}

bool ScrollView::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;
    sync_theme();

    for (bool vertical : {true, false}) {
        if (!scrollbar_interactive(vertical)) continue;
        ScrollState& state = vertical ? scroll_ : scroll_x_;
        const ScrollBarGeometry geometry = scrollbar_geometry(vertical);
        if (thumb_hit(geometry, vertical, pos)) {
            drag_.begin(vertical ? ScrollBarDrag::Axis::Vertical : ScrollBarDrag::Axis::Horizontal,
                        vertical ? pos.y : pos.x, state.offset());
            scrollbar_hovered_ = true;
            note_scroll_activity();
            return true;
        }
        if (geometry.hit_track.contains(pos)) {
            const float viewport = vertical ? viewport_.y : viewport_.x;
            const float direction = vertical
                ? (pos.y < geometry.thumb.pos.y ? -1.0f : 1.0f)
                : (pos.x < geometry.thumb.pos.x ? -1.0f : 1.0f);
            state.scroll_by(viewport * 0.9f * direction, true);
            place_content();
            note_scroll_activity();
            return true;
        }
    }
    return false;
}

bool ScrollView::on_mouse_move(glm::vec2 pos)
{
    bool over_scrollbar = false;
    for (bool vertical : {true, false}) {
        if (!scrollbar_interactive(vertical)) continue;
        if (scrollbar_geometry(vertical).hit_track.contains(pos)) {
            over_scrollbar = true;
            break;
        }
    }
    if (over_scrollbar != scrollbar_hovered_) {
        scrollbar_hovered_ = over_scrollbar;
        if (over_scrollbar) note_scroll_activity();
    }

    if (!drag_.active()) return false;
    const bool vertical = drag_.axis() == ScrollBarDrag::Axis::Vertical;
    ScrollState& state = vertical ? scroll_ : scroll_x_;
    if (state.max_offset() <= 0.0f) return false;
    const float value = drag_.update(vertical ? pos.y : pos.x, state.max_offset(),
                                     scrollbar_geometry(vertical));
    state.jump_to(value);
    place_content();
    note_scroll_activity();
    return true;
}

bool ScrollView::on_mouse_up(glm::vec2, int)
{
    if (!drag_.active()) return false;
    drag_.end();
    return true;
}

void ScrollView::on_mouse_leave()
{
    scrollbar_hovered_ = false;
}

bool ScrollView::on_key_down(event::KeyCode key, event::Modifier)
{
    auto move_vertical = [&](float delta, bool immediate) -> bool {
        if (axis_ != Axis::Vertical && axis_ != Axis::Both) return false;
        const bool changed = scroll_.scroll_by(delta, immediate);
        if (changed && immediate) place_content();
        return changed;
    };
    auto move_horizontal = [&](float delta, bool immediate) -> bool {
        if (axis_ != Axis::Horizontal && axis_ != Axis::Both) return false;
        const bool changed = scroll_x_.scroll_by(delta, immediate);
        if (changed && immediate) place_content();
        return changed;
    };
    const bool line = scroll_mode_ == ScrollMode::Line;
    bool changed = false;
    switch (key) {
        case event::KeyCode::Up:
            changed = move_vertical(-scroll_.line_step(), line);
            break;
        case event::KeyCode::Down:
            changed = move_vertical(scroll_.line_step(), line);
            break;
        case event::KeyCode::Left:
            changed = move_horizontal(-scroll_x_.line_step(), line);
            break;
        case event::KeyCode::Right:
            changed = move_horizontal(scroll_x_.line_step(), line);
            break;
        case event::KeyCode::PageUp:
            changed = move_vertical(-viewport_.y * 0.9f, line);
            break;
        case event::KeyCode::PageDown:
            changed = move_vertical(viewport_.y * 0.9f, line);
            break;
        case event::KeyCode::Home:
            if (axis_ == Axis::Horizontal) {
                const float before = scroll_x_.offset();
                scroll_x_.jump_to(0.0f);
                changed = std::fabs(scroll_x_.offset() - before) > 0.001f;
                place_content();
            } else {
                const float before = scroll_.offset();
                scroll_.jump_to(0.0f);
                changed = std::fabs(scroll_.offset() - before) > 0.001f;
                place_content();
            }
            break;
        case event::KeyCode::End:
            if (axis_ == Axis::Horizontal) {
                const float before = scroll_x_.offset();
                scroll_x_.jump_to(max_scroll(false));
                changed = std::fabs(scroll_x_.offset() - before) > 0.001f;
                place_content();
            } else {
                const float before = scroll_.offset();
                scroll_.jump_to(max_scroll(true));
                changed = std::fabs(scroll_.offset() - before) > 0.001f;
                place_content();
            }
            break;
        default:
            return false;
    }
    if (changed) {
        note_scroll_activity();
    }
    return changed;
}

void ScrollView::on_focus_gained()
{
    Node::on_focus_gained();
    note_scroll_activity();
    scrollbar_alpha_ = 1.0f;
}

void ScrollView::on_focus_lost()
{
    Node::on_focus_lost();
    scrollbar_idle_ = -fade_delay_;
}

bool ScrollView::target_visible() const
{
    if (!needed_v_ && !needed_h_) return false;
    switch (visibility_mode_) {
        case ScrollbarVisibility::Never:
            return false;
        case ScrollbarVisibility::Always:
            return true;
        case ScrollbarVisibility::OnFocus:
            return is_focused() || has_focus_within();
        case ScrollbarVisibility::Auto:
        default:
            return is_focused() || has_focus_within() || scrollbar_hovered_ || drag_.active();
    }
}

bool ScrollView::update_scrollbar_fade(float dt)
{
    const float before = scrollbar_alpha_;
    if (!scrollbar_timer_started_) {
        scrollbar_timer_started_ = true;
        scrollbar_idle_ = -fade_delay_;
    }
    if (target_visible()) {
        scrollbar_alpha_ = 1.0f;
        scrollbar_idle_ = -fade_delay_;
        return scrollbar_alpha_ != before;
    }
    if (scrollbar_alpha_ <= 0.0f) return false;
    scrollbar_idle_ += dt;
    if (scrollbar_idle_ <= 0.0f) return false;
    if (fade_duration_ <= 0.0f) {
        scrollbar_alpha_ = 0.0f;
        return scrollbar_alpha_ != before;
    }
    scrollbar_alpha_ = std::clamp(1.0f - scrollbar_idle_ / fade_duration_, 0.0f, 1.0f);
    return scrollbar_alpha_ != before;
}

bool ScrollView::on_update(float dt)
{
    if (dt <= 0.0f) return false;
    const bool moved = scroll_.update(dt);
    const bool moved_x = scroll_x_.update(dt);
    if (moved || moved_x) place_content();
    const bool fade_changed = update_scrollbar_fade(dt);
    return moved || moved_x || fade_changed;
}

void ScrollView::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    if (!content_) return;

    const glm::vec4 view_rect{bounds_.pos.x, bounds_.pos.y, viewport_.x, viewport_.y};
    list.push_clip({std::round(view_rect.x), std::round(view_rect.y),
                    std::round(view_rect.z), std::round(view_rect.w)});
    content_->append_to(list);
    list.pop_clip();

    if (visibility_mode_ == ScrollbarVisibility::Never || scrollbar_alpha_ <= 0.0f) return;

    const auto& t = ui_theme();
    const float alpha = std::clamp(scrollbar_alpha_, 0.0f, 1.0f);
    list.push_opacity(alpha);
    list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});
    for (bool vertical : {true, false}) {
        if (!scrollbar_needed(vertical)) continue;
        const ScrollBarGeometry geometry = scrollbar_geometry(vertical);
        const Rect track = geometry.track;
        const Rect thumb = geometry.thumb;
        const float bar_radius = corner_radius(t.radius_pill);
        const BoxStyle track_style = t.style(
            StyleRole::Track,
            scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal);
        // 极淡轨道：Overlay 滚动条只留必要存在感
        graphics::draw_rounded_rect(list, {track.pos.x, track.pos.y, track.size.x, track.size.y},
                                    bar_radius, with_alpha(track_style.fill,
                                                           scrollbar_hovered_ ? 0.55f : 0.28f));
        const BoxStyle thumb_style = visual_style(
            StyleRole::Thumb,
            drag_.active() ? ControlState::Pressed
                           : (scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal));
        graphics::draw_rounded_rect(list, {thumb.pos.x, thumb.pos.y, thumb.size.x, thumb.size.y},
                                    bar_radius, thumb_style.fill);
    }
    list.pop_clip();
    list.pop_opacity();
}
} // namespace xel::ui
