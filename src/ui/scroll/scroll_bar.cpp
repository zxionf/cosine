#include "ui/scroll/scroll_bar.hpp"

#include <algorithm>

namespace xel::ui
{
namespace
{
float thumb_length(float viewport, float content, float track_length, const ScrollBarStyle& style)
{
    if (content <= 0.0f) return track_length;
    // 轨道比最小滑块还短时（例如容器被压到 0 高） 直接退回轨道长度 避免 clamp 的 lo > hi
    const float min_thumb = std::min(style.min_thumb, track_length);
    const float ratio = std::clamp(viewport / content, 0.0f, 1.0f);
    return std::clamp(track_length * ratio, min_thumb, track_length);
}
} // namespace

ScrollBarGeometry ScrollBarGeometry::resolve(Rect bounds, float viewport, float content,
                                             float offset, float max_scroll, bool vertical,
                                             bool has_other, const ScrollBarStyle& style)
{
    const float width = std::max(0.0f, style.width);
    const float margin = std::max(0.0f, style.margin);
    const float hit_width = std::max(width, std::max(0.0f, style.hit_width));
    // 另一轴也显示时沿轴方向让出 width + margin（含分隔边距）
    const float reserved = has_other ? width + margin : 0.0f;
    const float usable_h = std::max(0.0f, bounds.size.y - margin * 2.0f - reserved);
    const float usable_w = std::max(0.0f, bounds.size.x - margin * 2.0f - reserved);

    ScrollBarGeometry out;
    if (vertical) {
        const float right = bounds.pos.x + bounds.size.x - margin;
        out.track = {{right - width, bounds.pos.y + margin}, {width, usable_h}};
        out.hit_track = {{right - hit_width, bounds.pos.y + margin}, {hit_width, usable_h}};
    } else {
        const float bottom = bounds.pos.y + bounds.size.y - margin;
        out.track = {{bounds.pos.x + margin, bottom - width}, {usable_w, width}};
        out.hit_track = {{bounds.pos.x + margin, bottom - hit_width}, {usable_w, hit_width}};
    }

    const float track_length = vertical ? out.track.size.y : out.track.size.x;
    const float length = thumb_length(viewport, content, track_length, style);
    const float t = max_scroll > 0.0f ? std::clamp(offset / max_scroll, 0.0f, 1.0f) : 0.0f;

    if (vertical) {
        out.thumb = {out.track.pos + glm::vec2{0.0f, (out.track.size.y - length) * t},
                     {out.track.size.x, length}};
    } else {
        out.thumb = {out.track.pos + glm::vec2{(out.track.size.x - length) * t, 0.0f},
                     {length, out.track.size.y}};
    }
    return out;
}

void ScrollBarDrag::begin(Axis axis, float pointer, float offset)
{
    axis_ = axis;
    start_pointer_ = pointer;
    start_offset_ = offset;
}

float ScrollBarDrag::update(float pointer, float max_scroll,
                            const ScrollBarGeometry& geometry) const
{
    if (axis_ == Axis::None || max_scroll <= 0.0f) return start_offset_;

    const bool vertical = axis_ == Axis::Vertical;
    const float track_length = vertical ? geometry.track.size.y : geometry.track.size.x;
    const float length = vertical ? geometry.thumb.size.y : geometry.thumb.size.x;
    const float travel = std::max(1.0f, track_length - length);

    const float delta = pointer - start_pointer_;
    return std::clamp(start_offset_ + delta * (max_scroll / travel), 0.0f, max_scroll);
}
} // namespace xel::ui
