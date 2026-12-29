#include "ui/widgets/containers/grid.hpp"

#include "ui/geom/layout_metrics.hpp"
#include "ui/layout/layout_utils.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>
#include <vector>

namespace xel::ui
{
namespace
{
int column_count(const std::vector<float>& widths)
{
    return widths.empty() ? 1 : static_cast<int>(widths.size());
}
} // namespace

// 一次网格求解的结果：列宽 / 行高 / 每个流式子项的内容尺寸
// measure 与 arrange 共用 避免两处各扫一遍子项（旧版重复 ~100 行）
struct Grid::Plan
{
    ColumnLayout columns;
    std::vector<std::size_t> flow;    // 流式子项在 children_ 里的下标
    std::vector<glm::vec2> cell_size; // 与 flow 同步
    std::vector<float> row_height;
    int rows = 0;
    float pad_l = 0.0f;
    float pad_r = 0.0f;
    float pad_t = 0.0f;
    float pad_b = 0.0f;

    float content_width(float spacing_x) const
    {
        float total = pad_l + pad_r;
        for (float w : columns.width) total += w;
        if (columns.width.size() > 1) {
            total += spacing_x * static_cast<float>(columns.width.size() - 1);
        }
        return total;
    }
    float content_height(float spacing_y) const
    {
        float total = pad_t + pad_b;
        for (float h : row_height) total += h;
        if (rows > 1) total += spacing_y * static_cast<float>(rows - 1);
        return total;
    }
};

Grid::Grid(float x, float y, float w, float height)
{
    set_pos(x, y);
    set_size(w, height);
    // 结构性默认值 不锁主题
    set_default_padding(4.0f);
}

Grid::Grid(glm::vec2 pos, glm::vec2 size)
{
    set_pos(pos);
    set_size(size);
    set_default_padding(4.0f);
}

Grid::~Grid() = default;

void Grid::set_context(UIContext* context)
{
    Node::set_context(context);
    if (context == nullptr) return;
    apply_theme_padding(context->theme().padding);
    apply_theme_spacing(context->theme().spacing);
}

void Grid::add(std::unique_ptr<Node> child)
{
    adopt(std::move(child));
}

void Grid::layout()
{
    arrange(bounds_);
}

void Grid::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    if (is_debug()) debug_rect(list);
    // z-index 控制同层绘制顺序（大的在上）；没有非零 z 时保持加入顺序
    for (Node* child : paint_order()) {
        if (child->visible()) child->append_to(list);
    }
}

void Grid::set_columns(int count)
{
    const int n = std::max(1, count);
    widths_.assign(static_cast<std::size_t>(n), -1.0f);
    mark_layout_dirty();
}

void Grid::set_column_widths(std::vector<float> widths)
{
    if (widths.empty()) widths.assign(1, -1.0f);
    widths_ = std::move(widths);
    mark_layout_dirty();
}

Align Grid::resolve_cell_align(const Node& child) const
{
    if (auto a = child.align_self()) return *a;
    return cell_align_;
}

Grid::ColumnLayout Grid::resolve_columns(float inner_w) const
{
    const int cols = column_count(widths_);
    ColumnLayout out;
    out.offset.assign(static_cast<std::size_t>(cols), 0.0f);
    out.width.assign(static_cast<std::size_t>(cols), 0.0f);

    const float gaps = spacing_x_ * static_cast<float>(cols - 1);
    const float available = std::max(0.0f, inner_w - gaps);

    float fixed_sum = 0.0f;
    float weight_sum = 0.0f;
    for (int i = 0; i < cols; ++i) {
        const float v = widths_[static_cast<std::size_t>(i)];
        if (v > 0.0f) {
            out.width[static_cast<std::size_t>(i)] = v;
            fixed_sum += v;
        } else {
            weight_sum += -v;
        }
    }

    float remaining = available - fixed_sum;
    if (weight_sum > 0.0f) {
        if (remaining <= 0.0f) {
            // 固定列已吃满（或超出）可用宽：等比压缩固定列 弹性列归零
            const float scale = available / std::max(fixed_sum, 1.0e-6f);
            for (int i = 0; i < cols; ++i) {
                if (widths_[static_cast<std::size_t>(i)] > 0.0f) {
                    out.width[static_cast<std::size_t>(i)] *= scale;
                }
            }
        } else {
            for (int i = 0; i < cols; ++i) {
                const float v = widths_[static_cast<std::size_t>(i)];
                if (v <= 0.0f) {
                    out.width[static_cast<std::size_t>(i)] = remaining * (-v) / weight_sum;
                }
            }
        }
    } else if (remaining < 0.0f) {
        // 全是固定列且超宽：等比压缩 避免负宽
        const float scale = available / std::max(fixed_sum, 1.0e-6f);
        for (int i = 0; i < cols; ++i) {
            out.width[static_cast<std::size_t>(i)] *= scale;
        }
    }

    float x = 0.0f;
    for (int i = 0; i < cols; ++i) {
        out.offset[static_cast<std::size_t>(i)] = x;
        x += out.width[static_cast<std::size_t>(i)] + spacing_x_;
    }
    return out;
}

// 一次求解：列宽 → 行高 → 每格内容尺寸 measure 只读尺寸 arrange 再按同一份 Plan 摆放
Grid::Plan Grid::plan(glm::vec2 constraints) const
{
    Plan out;
    const int cols = column_count(widths_);
    out.pad_l = padding_left();
    out.pad_r = padding_right();
    out.pad_t = padding_top();
    out.pad_b = padding_bottom();

    const float inner_w = is_bounded(constraints.x)
        ? std::max(0.0f, constraints.x - out.pad_l - out.pad_r)
        : kUnbounded;
    const float inner_h = is_bounded(constraints.y)
        ? std::max(0.0f, constraints.y - out.pad_t - out.pad_b)
        : kUnbounded;

    // 流式子项：隐藏与绝对定位子项不占格（本轮按规则跳过测量）
    out.flow.reserve(child_count());
    for (std::size_t i = 0; i < child_count(); ++i) {
        Node* child = child_at(i);
        if (child->display() != Display::Flow) {
            child->mark_measured();
            continue;
        }
        out.flow.push_back(i);
    }
    out.rows = out.flow.empty()
        ? 0
        : static_cast<int>((out.flow.size() + static_cast<std::size_t>(cols) - 1) /
                           static_cast<std::size_t>(cols));

    if (is_bounded(inner_w)) {
        out.columns = resolve_columns(inner_w);
    } else {
        // 无界宽：弹性列取该列子项的自然宽最大值 使「内容自适应」可用
        std::vector<float> natural(static_cast<std::size_t>(cols), 0.0f);
        for (std::size_t k = 0; k < out.flow.size(); ++k) {
            auto* child = child_at(out.flow[k]);
            const std::size_t ci = k % static_cast<std::size_t>(cols);
            const glm::vec2 cs = Node::measure_child(*child, {kUnbounded, kUnbounded});
            natural[ci] = std::max(natural[ci], child->margin_left() + cs.x + child->margin_right());
        }
        out.columns.width.assign(static_cast<std::size_t>(cols), 0.0f);
        out.columns.offset.assign(static_cast<std::size_t>(cols), 0.0f);
        float x = 0.0f;
        for (int i = 0; i < cols; ++i) {
            const std::size_t ci = static_cast<std::size_t>(i);
            out.columns.width[ci] = widths_[ci] > 0.0f ? widths_[ci] : natural[ci];
            out.columns.offset[ci] = x;
            x += out.columns.width[ci] + spacing_x_;
        }
    }

    out.cell_size.assign(out.flow.size(), glm::vec2{0.0f, 0.0f});
    out.row_height.assign(static_cast<std::size_t>(out.rows), 0.0f);
    for (std::size_t k = 0; k < out.flow.size(); ++k) {
        auto* child = child_at(out.flow[k]);
        const int row = static_cast<int>(k / static_cast<std::size_t>(cols));
        const std::size_t ci = k % static_cast<std::size_t>(cols);

        // cell_w 是列宽；margin 由 measure_child 内部扣 这里不再预先扣一次
        const float cell_w = out.columns.width[ci];
        glm::vec2 cs = Node::measure_child(*child, {cell_w, inner_h});
        cs.x = std::min(cs.x, cell_w);
        out.cell_size[k] = cs;
        out.row_height[static_cast<std::size_t>(row)] = std::max(
            out.row_height[static_cast<std::size_t>(row)],
            child->margin_top() + cs.y + child->margin_bottom());
    }
    return out;
}

glm::vec2 Grid::measure(glm::vec2 constraints)
{
    if (measure_cache_hit(constraints)) return measure_cached();

    const Plan solved = plan(constraints);
    // content_extent 只在 arrange 写（真实占用）：measure 不应污染诊断数据
    const glm::vec2 result =
        clamp_size({solved.content_width(spacing_x_), solved.content_height(spacing_y_)});
    store_measure(constraints, result);
    return result;
}

void Grid::arrange(Rect slot)
{
    set_geometry(slot);
    if (child_count() == 0) return;

    const Plan solved = plan({slot.size.x, slot.size.y});
    const int cols = column_count(widths_);
    const float inner_w = std::max(0.0f, slot.size.x - solved.pad_l - solved.pad_r);
    const float inner_h = std::max(0.0f, slot.size.y - solved.pad_t - solved.pad_b);

    float y = slot.pos.y + solved.pad_t;
    for (int r = 0; r < solved.rows; ++r) {
        const float cell_h = solved.row_height[static_cast<std::size_t>(r)];
        for (int c = 0; c < cols; ++c) {
            const std::size_t k = static_cast<std::size_t>(r) * static_cast<std::size_t>(cols)
                + static_cast<std::size_t>(c);
            if (k >= solved.flow.size()) break;

            auto* child = child_at(solved.flow[k]);
            const std::size_t ci = static_cast<std::size_t>(c);
            const Align a = resolve_cell_align(*child);

            const float avail_w = std::max(
                0.0f, solved.columns.width[ci] - child->margin_left() - child->margin_right());
            const float avail_h =
                std::max(0.0f, cell_h - child->margin_top() - child->margin_bottom());

            glm::vec2 size = solved.cell_size[k];
            float cx = 0.0f;
            float cy = 0.0f;

            // 百分比 / fill / fixed_size 不参与 stretch
            const bool pct_x = child->size_percent().x > 0.0f || child->fill_x();
            const bool pct_y = child->size_percent().y > 0.0f || child->fill_y();
            const bool stretch_x = a.stretch_x && !pct_x && !child->fixed_size();
            const bool stretch_y = a.stretch_y && !pct_y && !child->fixed_size();

            if (stretch_x) {
                size.x = avail_w;
                cx = solved.columns.offset[ci] + child->margin_left();
            } else {
                size.x = std::min(size.x, avail_w);
                cx = solved.columns.offset[ci] + child->margin_left() + (avail_w - size.x) * a.x;
            }

            if (stretch_y) {
                size.y = avail_h;
                cy = child->margin_top();
            } else {
                size.y = std::min(size.y, avail_h);
                cy = child->margin_top() + (avail_h - size.y) * a.y;
            }

            // stretch 后重 clamp aspect 与 clamp 一起求解
            const float ratio = child->aspect_ratio();
            if (ratio > 0.0f) {
                size = apply_aspect_clamp(size, ratio, child->min_size(), child->max_size());
            } else {
                size = child->clamp_size(size);
            }

            layout::arrange_child_if_needed(*child, {{slot.pos.x + solved.pad_l + cx, y + cy}, size});
        }
        y += cell_h + spacing_y_;
    }

    set_content_extent({inner_w, y - slot.pos.y - solved.pad_t});

    // 绝对定位子项：按自身坐标相对内容区放置 尺寸走同一套测量规则
    layout::place_positioned_children(*this, layout::content_rect(*this, slot), {inner_w, inner_h});
}
} // namespace xel::ui
