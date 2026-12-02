#include "ui/layout/measure_child.hpp"

#include "ui/geom/layout_metrics.hpp"

#include <algorithm>

namespace xel::ui::layout
{
glm::vec2 measure_child(Node& child, glm::vec2 constraints)
{
    if (child.measure_cache_hit(constraints)) return child.measure_cached();

    const auto available_axis = [](float extent, float before, float after) {
        if (!is_bounded(extent)) return extent; // 无界轴保持无界，否则减完 margin 会变成"有界"
        return std::max(0.0f, extent - before - after);
    };
    const glm::vec2 available{
        available_axis(constraints.x, child.margin_left(), child.margin_right()),
        available_axis(constraints.y, child.margin_top(), child.margin_bottom())};

    const glm::vec2 pct = child.size_percent();
    const bool fill_x = child.fill_x() && is_bounded(available.x);
    const bool fill_y = child.fill_y() && is_bounded(available.y);
    const bool pct_x = !fill_x && pct.x > 0.0f && is_bounded(available.x);
    const bool pct_y = !fill_y && pct.y > 0.0f && is_bounded(available.y);

    glm::vec2 spec = available;
    if (pct_x) spec.x = available.x * pct.x;
    if (pct_y) spec.y = available.y * pct.y;

    glm::vec2 size = child.measure(spec);
    if (fill_x || pct_x) size.x = spec.x;
    if (fill_y || pct_y) size.y = spec.y;

    glm::vec2 result = child.clamp_size(size);
    if (const float ratio = child.aspect_ratio(); ratio > 0.0f) {
        if (pct_y && !pct_x) size.x = size.y * ratio;
        else size.y = size.x / ratio;
        // aspect 与 clamp 一起求解：clamp 截断任一轴后回算另一轴保持比例。
        result = apply_aspect_clamp(size, ratio, child.min_size(), child.max_size());
    }
    child.mark_measured(); // 已测量：失效传播早退的不变量
    child.store_measure(constraints, result);
    return result;
}
} // namespace xel::ui::layout
