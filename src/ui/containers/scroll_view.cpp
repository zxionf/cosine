#include "ui/containers/scroll_view.hpp"

#include "ui/geom/layout_metrics.hpp"
#include "ui/style/style.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>

namespace xel::ui
{
ScrollView::ScrollView()
{
    // 双轴 fill：视口总是占据父级给的空间（内容超出时由内部滚动）。
    set_fill(true, true);
}

void ScrollView::set_content(std::unique_ptr<Widget> c)
{
    clear_children();
    content_ = nullptr;
    if (c) {
        content_ = c.get();
        adopt(std::move(c));
    }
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

void ScrollView::update_metrics(glm::vec2 outer)
{
    const auto& t = ui_theme();
    const float bar = t.scrollbar_width + 2.0f;

    viewport_ = outer;
    content_size_ = content_ ? content_->measure(content_constraints(viewport_)) : glm::vec2{};
    show_v_ = false;
    show_h_ = false;
    if (!content_) return;

    bool need_v = (axis_ == Axis::Vertical || axis_ == Axis::Both)
        && content_size_.y > viewport_.y + 0.5f;
    bool need_h = (axis_ == Axis::Horizontal || axis_ == Axis::Both)
        && content_size_.x > viewport_.x + 0.5f;

    if (need_v || need_h) {
        glm::vec2 reduced = outer;
        if (need_v) reduced.x = std::max(1.0f, reduced.x - bar);
        if (need_h) reduced.y = std::max(1.0f, reduced.y - bar);

        // 宽度变化可能影响换行内容，重新测量后再判定一次。
        content_size_ = content_->measure(content_constraints(reduced));
        viewport_ = reduced;
        need_v = (axis_ == Axis::Vertical || axis_ == Axis::Both)
            && content_size_.y > viewport_.y + 0.5f;
        need_h = (axis_ == Axis::Horizontal || axis_ == Axis::Both)
            && content_size_.x > viewport_.x + 0.5f;
    }

    show_v_ = need_v;
    show_h_ = need_h;
}

float ScrollView::max_scroll(bool vertical) const
{
    if (vertical) {
        if (!show_v_) return 0.0f;
        return std::max(0.0f, content_size_.y - viewport_.y);
    }
    if (!show_h_) return 0.0f;
    return std::max(0.0f, content_size_.x - viewport_.x);
}

glm::vec2 ScrollView::clamp_offset(glm::vec2 offset) const
{
    return {
        std::clamp(offset.x, 0.0f, max_scroll(false)),
        std::clamp(offset.y, 0.0f, max_scroll(true))
    };
}

void ScrollView::set_scroll_offset(glm::vec2 offset)
{
    // 程序化跳转：目标同步，立即生效（不排队过渡）。
    offset_ = clamp_offset(offset);
    target_ = offset_;
    place_content();
    mark_layout_dirty();
}

bool ScrollView::scrollbar_visible(bool vertical) const
{
    return vertical ? show_v_ : show_h_;
}

Rect ScrollView::scrollbar_track_rect(bool vertical) const
{
    const auto& t = ui_theme();
    const float width = t.scrollbar_width;
    const float margin = 2.0f;

    if (vertical) {
        const float reserved_h = show_h_ ? width + margin : 0.0f;
        return {
            {bounds_.pos.x + bounds_.size.x - width - margin, bounds_.pos.y + margin},
            {width, std::max(0.0f, bounds_.size.y - margin * 2.0f - reserved_h)}
        };
    }
    const float reserved_w = show_v_ ? width + margin : 0.0f;
    return {
        {bounds_.pos.x + margin, bounds_.pos.y + bounds_.size.y - width - margin},
        {std::max(0.0f, bounds_.size.x - margin * 2.0f - reserved_w), width}
    };
}

float ScrollView::thumb_length(bool vertical, const Rect& track) const
{
    const auto& t = ui_theme();
    const float viewport = vertical ? viewport_.y : viewport_.x;
    const float content = vertical ? content_size_.y : content_size_.x;
    if (content <= 0.0f) return vertical ? track.size.y : track.size.x;

    const float track_length = vertical ? track.size.y : track.size.x;
    // 轨道比最小滑块还短时（例如容器被压到 0 高），直接退回轨道长度，避免 clamp 的 lo > hi。
    const float min_thumb = std::min(t.scrollbar_min_thumb, track_length);
    const float ratio = std::clamp(viewport / content, 0.0f, 1.0f);
    return std::clamp(track_length * ratio, min_thumb, track_length);
}

Rect ScrollView::scrollbar_thumb_rect(bool vertical) const
{
    const Rect track = scrollbar_track_rect(vertical);
    const float length = thumb_length(vertical, track);
    const float max = max_scroll(vertical);
    const float offset = vertical ? offset_.y : offset_.x;
    const float t = max > 0.0f ? std::clamp(offset / max, 0.0f, 1.0f) : 0.0f;

    if (vertical) {
        return {track.pos + glm::vec2{0.0f, (track.size.y - length) * t}, {track.size.x, length}};
    }
    return {track.pos + glm::vec2{(track.size.x - length) * t, 0.0f}, {length, track.size.y}};
}

glm::vec2 ScrollView::measure(glm::vec2 constraints)
{
    update_metrics(constraints);
    // 报“自然尺寸”（内容尺寸）；双轴 fill 由 measure_child 在布置前覆成可用尺寸。
    return content_size_;
}

void ScrollView::place_content()
{
    if (!content_) return;
    // 像素对齐：内容位置取整，避免停留在半像素上；
    // 滚动条 thumb 仍用原始 offset，保持滚动跟手的连续性。
    content_->arrange({
        {bounds_.pos.x - std::round(offset_.x), bounds_.pos.y - std::round(offset_.y)},
        content_size_
    });
}

void ScrollView::arrange(Rect slot)
{
    if (!scroll_mode_override_) scroll_mode_ = ui_theme().scroll_mode;
    set_geometry(slot);
    update_metrics(slot.size);
    offset_ = clamp_offset(offset_);
    target_ = clamp_offset(target_);
    place_content();
}

bool ScrollView::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds().contains(pos)) return false;

    const float step = scroll_mode_ == ScrollMode::Line ? line_step_ : scroll_speed_;
    if (axis_ == Axis::Vertical || axis_ == Axis::Both) {
        target_.y -= delta.y * step;
    }
    if (axis_ == Axis::Horizontal || axis_ == Axis::Both) {
        target_.x -= delta.x * step;
    }
    target_ = clamp_offset(target_);
    idle_ = 0.0f;

    // Line 模式立即到位；Smooth / Fast 由 on_update(dt) 推进。
    if (scroll_mode_ == ScrollMode::Line) {
        offset_ = target_;
        place_content();
        mark_layout_dirty();
    }
    return true;
}

bool ScrollView::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;

    // 先命中滑块，再命中轨道（翻页）。
    for (bool vertical : {true, false}) {
        if (!scrollbar_visible(vertical)) continue;
        const Rect thumb = scrollbar_thumb_rect(vertical);
        if (thumb.contains(pos)) {
            dragging_ = vertical ? Drag::Vertical : Drag::Horizontal;
            drag_start_offset_ = vertical ? offset_.y : offset_.x;
            drag_start_pos_ = vertical ? pos.y : pos.x;
            return true;
        }
        const Rect track = scrollbar_track_rect(vertical);
        if (track.contains(pos)) {
            const float viewport = vertical ? viewport_.y : viewport_.x;
            const float direction = vertical
                ? (pos.y < thumb.pos.y ? -1.0f : 1.0f)
                : (pos.x < thumb.pos.x ? -1.0f : 1.0f);
            const float delta = viewport * 0.9f * direction;
            if (vertical) offset_.y += delta;
            else          offset_.x += delta;
            offset_ = clamp_offset(offset_);
            target_ = offset_;
            place_content();
            mark_layout_dirty();
            return true;
        }
    }
    return false;
}

bool ScrollView::on_mouse_move(glm::vec2 pos)
{
    if (dragging_ == Drag::None) return false;

    const bool vertical = dragging_ == Drag::Vertical;
    const Rect track = scrollbar_track_rect(vertical);
    const float length = thumb_length(vertical, track);
    const float track_length = vertical ? track.size.y : track.size.x;
    const float travel = std::max(1.0f, track_length - length);
    const float max = max_scroll(vertical);
    if (max <= 0.0f) return false;

    const float current = vertical ? pos.y : pos.x;
    const float delta = current - drag_start_pos_;
    const float value = std::clamp(drag_start_offset_ + delta * (max / travel), 0.0f, max);

    if (vertical) offset_.y = value;
    else          offset_.x = value;
    target_ = offset_;
    place_content();
    mark_layout_dirty();
    return true;
}

bool ScrollView::on_mouse_up(glm::vec2, int)
{
    if (dragging_ == Drag::None) return false;
    dragging_ = Drag::None;
    return true;
}

void ScrollView::on_update(float dt)
{
    if (scroll_mode_ == ScrollMode::Line || dt <= 0.0f) return;

    const glm::vec2 delta = target_ - offset_;
    if (std::abs(delta.x) < 0.01f && std::abs(delta.y) < 0.01f) {
        idle_ = 0.0f;
        return;
    }

    idle_ += dt;

    // 帧率无关的指数逼近：同样的总时长，不同 dt 分割不影响收敛轨迹。
    float tau = smoothing_;
    float snap = 0.25f;
    if (scroll_mode_ == ScrollMode::Fast) {
        // 基础时间常数就比 Smooth 小；停止输入 0.1s 后再减半，做到「一停就定」。
        tau = std::max(0.03f, smoothing_ * 0.4f);
        snap = 0.5f;
        if (idle_ > 0.1f) tau *= 0.5f;
    }

    const float k = tau > 0.0f ? (1.0f - std::exp(-dt / tau)) : 1.0f;
    offset_ += delta * k;

    // 接近目标时吸附，避免无限逼近停在亚像素上。
    if (std::abs(target_.x - offset_.x) < snap) offset_.x = target_.x;
    if (std::abs(target_.y - offset_.y) < snap) offset_.y = target_.y;

    offset_ = clamp_offset(offset_);
    // 只平移内容，不触发整树重排。
    place_content();
}

void ScrollView::append_to(graphics::DrawList& list) const
{
    if (!content_) return;

    // 内容只画在可滚动区域内，滚动条区域留白。
    // 裁剪边界对齐到像素网格：内容位置已取整（place_content），两者一致后
    // 渲染层向外取整的 scissor 不会比内容区多出 1px。
    list.push_clip({std::round(bounds_.pos.x), std::round(bounds_.pos.y),
                    std::round(viewport_.x), std::round(viewport_.y)});
    content_->append_to(list);
    list.pop_clip();

    const auto& t = ui_theme();
    for (bool vertical : {true, false}) {
        if (!scrollbar_visible(vertical)) continue;

        const Rect track = scrollbar_track_rect(vertical);
        const Rect thumb = scrollbar_thumb_rect(vertical);

        list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});
        const float bar_radius = corner_radius(t.radius_pill);
        // 槽走 Track、滑块走独立的 Thumb 角色（同一 role 同一帧只能一个 state）。
        // 槽是静态底色，直接读主题：不用过渡，也就不会和滑块抢同一个过渡槽。
        const BoxStyle track_style = t.style(StyleRole::Track, ControlState::Normal);
        graphics::append_rounded_rect(list, {track.pos.x, track.pos.y, track.size.x, track.size.y},
                                      bar_radius, track_style.fill);
        const BoxStyle thumb_style = visual_style(
            StyleRole::Thumb, dragging_ != Drag::None ? ControlState::Pressed : ControlState::Normal);
        graphics::append_rounded_rect(list, {thumb.pos.x, thumb.pos.y, thumb.size.x, thumb.size.y},
                                      bar_radius, thumb_style.fill);
        list.pop_clip();
    }
}
} // namespace xel::ui
