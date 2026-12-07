#pragma once

#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/node.hpp"
#include "ui/widgets/views/list_view.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace xel::ui
{
struct TableColumn
{
    std::string title;
    // width <= 0 表示弹性列：剩余宽度在弹性列之间均分
    float width = 120.0f;
    enum class Align { Left, Center, Right };
    Align align = Align::Left;
};

// 表格：固定表头 + 可滚动的内容区 行可选中
class Table : public ListView
{
public:
    NodeRole semantics_role() const override { return NodeRole::Table; }
    Table(float width = 480.0f, float height = 240.0f)
    {
        set_min_size({width, height});
        set_max_size({width, height});
        set_stable_gutter(true);
    }

    void set_columns(std::vector<TableColumn> columns)
    {
        columns_ = std::move(columns);
        mark_layout_dirty();
    }
    const std::vector<TableColumn>& columns() const { return columns_; }

    void set_rows(std::vector<std::vector<std::string>> rows)
    {
        rows_ = std::move(rows);
        if (selected_ >= static_cast<int>(rows_.size())) selected_ = -1;
        set_scroll_value(0.0f);
        mark_layout_dirty();
    }
    void add_row(std::vector<std::string> row)
    {
        rows_.push_back(std::move(row));
        mark_layout_dirty();
    }
    void clear_rows()
    {
        rows_.clear();
        ListView::clear_selection(false);
        set_scroll_value(0.0f);
        mark_layout_dirty();
    }

    std::size_t row_count() const { return rows_.size(); }
    const std::vector<std::vector<std::string>>& rows() const { return rows_; }

    // 选中/行高/滚动/回调均继承自 ListView

    // 选中/行高/滚动均来自 ListView；Table 只额外拥有表头与多列
    std::size_t item_count() const override { return rows_.size(); }
    // 视口要去掉表头高度（ListView 默认用 bounds_.size.y）
    float viewport_height() const override { return body_height(); }
    Rect list_body() const override
    {
        return {{bounds_.pos.x, bounds_.pos.y + header_height_},
                {bounds_.size.x, body_height()}};
    }
    // 单行绘制：斑马纹/选中/悬停背景 + 列循环 行窗口/像素对齐由 ListView::append_rows 负责
    void draw_row(graphics::DrawList& list, std::size_t index, Rect row, bool selected) const override
    {
        const auto& t = ui_theme();
        const bool is_hovered = static_cast<int>(index) == hovered_;
        const float row_radius = corner_radius(t.radius_small);

        if (selected) {
            // 选中行走 RowSelected 角色
            const BoxStyle sel = t.style(StyleRole::RowSelected, ControlState::Normal);
            graphics::append_rounded_rect(list, {row.pos.x + 2.0f, row.pos.y, row.size.x - 4.0f, row.size.y},
                                          row_radius, sel.fill);
        } else if (is_hovered) {
            const BoxStyle row_style = t.style(StyleRole::Row, ControlState::Hovered);
            graphics::append_rounded_rect(list, {row.pos.x + 2.0f, row.pos.y, row.size.x - 4.0f, row.size.y},
                                          row_radius, row_style.fill);
        } else if (striped_ && (index % 2) == 1) {
            graphics::append_rounded_rect(list, {row.pos.x + 2.0f, row.pos.y, row.size.x - 4.0f, row.size.y},
                                          row_radius, t.row_stripe);
        }

        float x = row.pos.x;
        const auto& cells = rows_[index];
        for (std::size_t col = 0; col < widths_.size(); ++col) {
            const std::string& text = col < cells.size() ? cells[col] : empty_;
            // 行文字色取 Row 角色
            draw_cell(list, text, x, row.pos.y, widths_[col], row.size.y,
                      col < columns_.size() ? columns_[col].align : TableColumn::Align::Left,
                      t.style(StyleRole::Row, ControlState::Normal).text, x,
                      row.pos.x + row.size.x);
            x += widths_[col];
        }
    }
    void set_header_height(float height)
    {
        header_height_ = std::max(0.0f, height);
        mark_layout_dirty();
    }
    float header_height() const { return header_height_; }
    void set_striped(bool striped) { striped_ = striped; }
    bool striped() const { return striped_; }

    // 0（默认）= 跟随主题字号；FileBrowser 这类列表会显式指定
    void set_text_size(float size)
    {
        text_size_ = size > 0.0f ? size : 0.0f;
        mark_layout_dirty();
    }
    float text_size() const { return text_size_; }

    float scroll_offset() const { return scroll_.offset(); }

    // 滚动模式：Smooth = 滚轮只改目标、位置平滑逼近；Line = 立即到位（按行）
    void set_scroll_mode(ScrollMode mode) { scroll_.set_mode(mode); }
    ScrollMode scroll_mode() const { return scroll_.mode(); }
    void set_scroll_smoothing(float seconds) { scroll_.set_smoothing(seconds); }
    float scroll_smoothing() const { return scroll_.smoothing(); }
    float scroll_target() const { return scroll_.target(); }

    // 立即设置滚动值并同步目标（程序化、键盘、结构变化时用）
    void set_scroll_value(float value) { scroll_.jump_to(value); }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        (void)constraints;
        // 尺寸由 min/max 决定（构造时固定）；不读 bounds_ 避免依赖 arrange 顺序
        return clamp_size(min_size());
    }
    bool fixed_size() const override { return true; }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        // 视口/内容变化后重新夹取 保留平滑目标（只按新范围收紧）
        scroll_.set_range(body_height(), content_height());
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();

        const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        const BoxStyle surface = t.style(StyleRole::Surface, ControlState::Normal);
        const float panel_radius = corner_radius(surface.radius);
        graphics::append_rounded_rect(list, bounds, panel_radius, surface.fill);

        list.push_clip({std::round(bounds_.pos.x), std::round(bounds_.pos.y),
                        std::round(bounds_.size.x), std::round(bounds_.size.y)});

        const float header_h = header_height_;
        const float bar_w_probe = scrollbar_width();
        const float body_w_probe = std::max(0.0f, bounds_.size.x - bar_w_probe);
        // 列宽按「去掉滚动条后的正文宽度」分配 否则右对齐的最后一列会被滚动条裁掉
        widths_ = column_widths(body_w_probe);

        if (header_h > 0.0f) {
            const BoxStyle header_style = t.style(StyleRole::Control, ControlState::Pressed);
            graphics::Rectangle header{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, header_h,
                                       header_style.fill};
            header.append_to(list);

            float x = bounds_.pos.x;
            for (std::size_t i = 0; i < columns_.size() && i < widths_.size(); ++i) {
                draw_cell(list, columns_[i].title, x, bounds_.pos.y, widths_[i], header_h,
                          columns_[i].align,
                          t.style(StyleRole::Row, ControlState::Normal).text, x,
                          bounds_.pos.x + body_w_probe);
                x += widths_[i];
            }
            graphics::Rectangle line{bounds_.pos.x, bounds_.pos.y + header_h - 1.0f,
                                     bounds_.size.x, 1.0f, t.panel_border};
            line.append_to(list);
        }

        const float body_top = bounds_.pos.y + header_h;
        const float body_h = std::max(0.0f, bounds_.size.y - header_h);
        const float bar_w = scrollbar_width();
        const float body_w = std::max(0.0f, bounds_.size.x - bar_w);

        list.push_clip({std::round(bounds_.pos.x), std::round(body_top),
                        std::round(body_w), std::round(body_h)});

        // 行循环统一走 ListView::append_rows（像素对齐、可见窗口、裁剪都在基类）
        append_rows(list, Rect{{bounds_.pos.x, body_top}, {body_w, body_h}});
        list.pop_clip();

        draw_scrollbar(list);

        append_focus_ring(list, bounds, panel_radius);

        list.pop_clip();
    }

    bool hit_testable() const override { return true; }
    bool focusable() const override { return true; }
    Overflow overflow() const override { return Overflow::Clip; }

    void on_mouse_enter() override { hovered_ = hovered_row(last_mouse_); }
    void on_mouse_leave() override
    {
        hovered_ = -1;
        ListView::on_mouse_leave();
    }
    void on_hover(glm::vec2 pos) override
    {
        last_mouse_ = pos;
        hovered_ = hovered_row(pos);
    }

    bool on_click(glm::vec2 pos, int) override
    {
        if (scrollbar_contains(pos)) return true;
        const int row = row_at(pos);
        if (row < 0) return false;
        set_selected(row);
        return true;
    }

    // 导航键（Up/Down/Home/End）由 ListView 统一处理 Table 没有额外键

    void on_focus_lost() override
    {
        Node::on_focus_lost();
    }

private:
    float font_size() const
    {
        const auto& t = ui_theme();
        return text_size_ > 0.0f ? text_size_ : t.text_size;
    }

    float body_height() const { return std::max(0.0f, bounds_.size.y - header_height_); }
    float content_height() const { return static_cast<float>(rows_.size()) * row_height_; }

    std::vector<float> column_widths(float available_width) const
    {
        std::vector<float> widths;
        widths.reserve(columns_.size());
        float fixed = 0.0f;
        int flex_count = 0;
        for (const auto& column : columns_) {
            if (column.width > 0.0f) {
                widths.push_back(column.width);
                fixed += column.width;
            } else {
                widths.push_back(0.0f);
                ++flex_count;
            }
        }
        if (flex_count > 0) {
            const float remaining = std::max(0.0f, available_width - fixed);
            const float share = remaining / static_cast<float>(flex_count);
            for (auto& width : widths) {
                if (width <= 0.0f) width = share;
            }
        }
        return widths;
    }

    float text_advance(const std::string& text) const
    {
        // const auto& t = ui_theme();
        if (auto* atlas = font_atlas()) return atlas->measure(text, font_size()).x;
        return graphics::FontAtlas::estimate_text_width(text, font_size());
    }

    void draw_cell(graphics::DrawList& list, const std::string& text,
                   float x, float y, float width, float height,
                   TableColumn::Align align, glm::vec4 color,
                   float clip_left, float clip_right) const
    {
        auto* atlas = font_atlas();
        if (!atlas || text.empty()) return;

        const auto& t = ui_theme();
        const float pad = t.padding;
        const float text_w = text_advance(text);
        const float available = std::max(0.0f, width - pad * 2.0f);
        float text_x = x + pad;
        switch (align) {
            case TableColumn::Align::Center: text_x = x + (width - text_w) * 0.5f; break;
            case TableColumn::Align::Right: text_x = x + width - pad - text_w; break;
            case TableColumn::Align::Left: break;
        }
        if (text_x < x + pad) text_x = x + pad;
        // 行高居中：用行高而不是字号
        const float text_y = atlas->centered_text_y(font_size(), y, height);

        list.push_clip({std::max(x + pad * 0.5f, clip_left), y,
                        std::min(available + pad, std::max(0.0f, clip_right - x)), height});
        atlas->append_text(list, text_x, text_y, font_size(), text, color);
        list.pop_clip();
    }

    // 滚动条绘制由 ListView 基类提供（draw_scrollbar）

    int row_at(glm::vec2 pos) const
    {
        if (scrollbar_contains(pos)) return -1;
        const float body_top = bounds_.pos.y + header_height_;
        if (pos.y < body_top || pos.y > bounds_.pos.y + bounds_.size.y) return -1;
        if (pos.x < bounds_.pos.x || pos.x > bounds_.pos.x + bounds_.size.x) return -1;
        // 统一用 ListView 的 row_at（基于 snapped_offset 与绘制一致）
        return ListView::row_at(pos.y, body_top);
    }

    int hovered_row(glm::vec2 pos) const { return row_at(pos); }

public:
    // 公共行命中：需要把滚动/行高/表头口径外包给 Table 的宿主（FileBrowser）用
    // 返回值 -1 表示未命中行（表头/滚动条/空白/越界）
    int hit_row(glm::vec2 pos) const { return row_at(pos); }
    // ListView 的右键上报需要行号：直接复用它自己的 row_at
    int row_at_pos(glm::vec2 pos) const override { return row_at(pos); }

private:
    std::vector<TableColumn> columns_;
    std::vector<std::vector<std::string>> rows_;
    mutable std::vector<float> widths_; // append_to 算好列宽 draw_row 复用
    std::string empty_;
    int hovered_ = -1;
    glm::vec2 last_mouse_{-1.0f, -1.0f};
    float header_height_ = 30.0f;
    bool striped_ = true;
    float text_size_ = 0.0f;
};
} // namespace xel::ui
