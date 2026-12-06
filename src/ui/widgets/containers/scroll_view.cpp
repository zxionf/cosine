#include "ui/widgets/containers/scroll_view.hpp"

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
    // 双轴 fill：视口总是占据父级给的空间（内容超出时由内部滚动）
    set_fill(true, true);
}

void ScrollView::set_content(std::unique_ptr<Node> c)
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
    const float bar = t.scrollbar_width + t.scrollbar_margin;

    viewport_ = outer;
    content_size_ = content_ ? content_->measure(content_constraints(viewport_)) : glm::vec2{};
    show_v_ = false;
    show_h_ = false;
    if (!content_) return;

    const bool allow_v = axis_ == Axis::Vertical || axis_ == Axis::Both;
    const bool allow_h = axis_ == Axis::Horizontal || axis_ == Axis::Both;
    bool need_v = allow_v && content_size_.y > viewport_.y + 0.5f;
    bool need_h = allow_h && content_size_.x > viewport_.x + 0.5f;

    const bool reserve_v = allow_v && (need_v || stable_gutter_);
    const bool reserve_h = allow_h && (need_h || stable_gutter_);
    if (reserve_v || reserve_h) {
        glm::vec2 reduced = outer;
        if (reserve_v) reduced.x = std::max(1.0f, reduced.x - bar);
        if (reserve_h) reduced.y = std::max(1.0f, reduced.y - bar);

        // 宽度变化可能影响换行内容 重新测量后再判定一次
        content_size_ = content_->measure(content_constraints(reduced));
        viewport_ = reduced;
        need_v = allow_v && content_size_.y > viewport_.y + 0.5f;
        need_h = allow_h && content_size_.x > viewport_.x + 0.5f;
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
    // 程序化跳转：目标同步 立即生效（不排队过渡）
    offset_ = clamp_offset(offset);
    target_ = offset_;
    place_content();
    mark_layout_dirty();
}

bool ScrollView::scrollbar_visible(bool vertical) const
{
    return vertical ? show_v_ : show_h_;
}

ScrollBarStyle ScrollView::scrollbar_style() const
{
    return make_scrollbar_style(ui_theme());
}

ScrollBarGeometry ScrollView::scrollbar_geometry(bool vertical) const
{
    return ScrollBarGeometry::resolve(bounds_, vertical ? viewport_.y : viewport_.x,
                                      vertical ? content_size_.y : content_size_.x,
                                      vertical ? offset_.y : offset_.x, max_scroll(vertical),
                                      vertical, vertical ? show_h_ : show_v_,
                                      scrollbar_style());
}

Rect ScrollView::scrollbar_track_rect(bool vertical) const
{
    return scrollbar_geometry(vertical).track;
}

float ScrollView::thumb_length(bool vertical, const Rect&) const
{
    return vertical ? scrollbar_geometry(true).thumb.size.y
                    : scrollbar_geometry(false).thumb.size.x;
}

Rect ScrollView::scrollbar_thumb_rect(bool vertical) const
{
    return scrollbar_geometry(vertical).thumb;
}

glm::vec2 ScrollView::measure(glm::vec2 constraints)
{
    update_metrics(constraints);
    // 报“自然尺寸”（内容尺寸）；双轴 fill 由 measure_child 在布置前覆成可用尺寸
    return content_size_;
}

void ScrollView::place_content()
{
    if (!content_) return;
    // 像素对齐：内容位置取整 避免停留在半像素上；
    // 滚动条 thumb 仍用原始 offset 保持滚动跟手的连续性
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

    const float step = scroll_mode_ == ScrollMode::Line
        ? (line_step_override_ ? line_step_ : ui_theme().wheel_step)
        : (scroll_speed_override_ ? scroll_speed_ : ui_theme().wheel_step);
    const glm::vec2 before = target_;
    if (axis_ == Axis::Vertical || axis_ == Axis::Both) {
        target_.y -= delta.y * step;
    }
    if (axis_ == Axis::Horizontal || axis_ == Axis::Both) {
        target_.x -= delta.x * step;
    }
    target_ = clamp_offset(target_);
    idle_ = 0.0f;

    // Line 模式立即到位；Smooth / Fast 由 on_update(dt) 推进
    if (scroll_mode_ == ScrollMode::Line) {
        offset_ = target_;
        place_content();
        mark_layout_dirty();
    }

    // 到达边缘时返回 false 让滚轮事件继续冒泡给外层可滚动容器
    return std::abs(target_.x - before.x) > 0.001f
        || std::abs(target_.y - before.y) > 0.001f;
}

bool ScrollView::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;

    // 先命中滑块 再命中轨道（翻页）
    for (bool vertical : {true, false}) {
        if (!scrollbar_visible(vertical)) continue;
        const ScrollBarGeometry geometry = scrollbar_geometry(vertical);
        if (geometry.thumb.contains(pos)) {
            drag_.begin(vertical ? ScrollBarDrag::Axis::Vertical : ScrollBarDrag::Axis::Horizontal,
                        vertical ? pos.y : pos.x, vertical ? offset_.y : offset_.x);
            return true;
        }
        if (geometry.track.contains(pos)) {
            const float viewport = vertical ? viewport_.y : viewport_.x;
            const float direction = vertical
                ? (pos.y < geometry.thumb.pos.y ? -1.0f : 1.0f)
                : (pos.x < geometry.thumb.pos.x ? -1.0f : 1.0f);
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
    bool over_scrollbar = false;
    for (bool vertical : {true, false}) {
        if (scrollbar_visible(vertical) && scrollbar_track_rect(vertical).contains(pos)) {
            over_scrollbar = true;
            break;
        }
    }
    scrollbar_hovered_ = over_scrollbar;

    if (!drag_.active()) return false;

    const bool vertical = drag_.axis() == ScrollBarDrag::Axis::Vertical;
    const float max = max_scroll(vertical);
    if (max <= 0.0f) return false;

    const float value = drag_.update(vertical ? pos.y : pos.x, max, scrollbar_geometry(vertical));
    if (vertical) offset_.y = value;
    else          offset_.x = value;
    target_ = offset_;
    place_content();
    mark_layout_dirty();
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

void ScrollView::on_update(float dt)
{
    if (scroll_mode_ == ScrollMode::Line || dt <= 0.0f) return;

    const glm::vec2 delta = target_ - offset_;
    if (std::abs(delta.x) < 0.01f && std::abs(delta.y) < 0.01f) {
        idle_ = 0.0f;
        return;
    }

    idle_ += dt;

    // 帧率无关的指数逼近：同样的总时长 不同 dt 分割不影响收敛轨迹
    float tau = smoothing_;
    float snap = 0.25f;
    if (scroll_mode_ == ScrollMode::Fast) {
        // 基础时间常数就比 Smooth 小；停止输入 0.1s 后再减半 做到「一停就定」
        tau = std::max(0.03f, smoothing_ * 0.4f);
        snap = 0.5f;
        if (idle_ > 0.1f) tau *= 0.5f;
    }

    const float k = tau > 0.0f ? (1.0f - std::exp(-dt / tau)) : 1.0f;
    offset_ += delta * k;

    // 接近目标时吸附 避免无限逼近停在亚像素上
    if (std::abs(target_.x - offset_.x) < snap) offset_.x = target_.x;
    if (std::abs(target_.y - offset_.y) < snap) offset_.y = target_.y;

    offset_ = clamp_offset(offset_);
    // 只平移内容 不触发整树重排
    place_content();
}

void ScrollView::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    if (!content_) return;

    // 内容只画在可滚动区域内 滚动条区域留白
    // 裁剪边界对齐到像素网格：内容位置已取整（place_content） 两者一致后
    // 渲染层向外取整的 scissor 不会比内容区多出 1px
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
        // 槽走 Track、滑块走独立的 Thumb 角色（同一 role 同一帧只能一个 state）
        // 槽是静态底色 直接读主题：不用过渡 也就不会和滑块抢同一个过渡槽
        const BoxStyle track_style = t.style(
            StyleRole::Track,
            scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal);
        graphics::append_rounded_rect(list, {track.pos.x, track.pos.y, track.size.x, track.size.y},
                                      bar_radius, track_style.fill);
        const BoxStyle thumb_style = visual_style(
            StyleRole::Thumb,
            drag_.active() ? ControlState::Pressed
                           : (scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal));
        graphics::append_rounded_rect(list, {thumb.pos.x, thumb.pos.y, thumb.size.x, thumb.size.y},
                                      bar_radius, thumb_style.fill);
        list.pop_clip();
    }
}
} // namespace xel::ui
