#pragma once

#include "graphics/shapes.hpp"

#include "ui/geom/layout_metrics.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/glyphs.hpp"
#include "ui/style/theme.hpp"
#include "ui/node.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace xel::ui
{
// 可折叠标题条：panel_bg 底 + 折叠三角 + 标题
// 只负责「长什么样」与展开状态；命中与切换由宿主控件处理
// （Section / Window 的标题栏各有自己的命中语义 套在一起反而更绕）
class CollapsibleHeader : public Node
{
public:
    explicit CollapsibleHeader(std::string title = {}) : title_(std::move(title))
    {
        // 标题栏横向铺满父级（与 Section 一致）
        set_fill(true, false);
    }

    void set_title(std::string title)
    {
        title_ = std::move(title);
        mark_layout_dirty();
    }
    const std::string& title() const { return title_; }

    void set_expanded(bool expanded) { expanded_ = expanded; }
    bool expanded() const { return expanded_; }

    // 0 = 跟随主题（control_height * 0.72 且不低于 text_size + 10）
    void set_height(float height)
    {
        height_hint_ = std::max(0.0f, height);
        mark_layout_dirty();
    }
    float height() const
    {
        if (height_hint_ > 0.0f) return height_hint_;
        const auto& t = ui_theme();
        return std::max(t.control_height * 0.72f, t.text_size + 10.0f);
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        // 报“自然宽”（标题文字宽 + 左侧留白）；实际宽度由 fill_x 在 arrange 里拉满
        const auto& t = ui_theme();
        const float text_w = font_atlas() != nullptr
            ? font_atlas()->measure_width(title_, t.text_size)
            : graphics::FontAtlas::estimate_text_width(title_, t.text_size);
        const float natural = text_w + 30.0f + t.padding;
        const float width = is_bounded(constraints.x) ? std::min(constraints.x, natural) : natural;
        return {width, height()};
    }

    void arrange(Rect slot) override
    {
        // 高度由标题栏决定（不是 slot.size.y） 所以先算高度再一次性写几何
        set_geometry({slot.pos, {slot.size.x, height()}});
    }

    bool hit_testable() const override { return false; }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();
        const float hh = height();
        graphics::draw_rect(list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, hh}, t.panel_bg);

        // 展开朝下 收起朝右 与 Window / TreeView 共用同一 45° 绘制
        const float cy = bounds_.pos.y + hh * 0.5f;
        const float glyph_size = std::min(16.0f, std::max(8.0f, hh - 4.0f));
        paint::chevron(list,
                       {{bounds_.pos.x + 8.0f, cy - glyph_size * 0.5f},
                        {glyph_size, glyph_size}},
                       expanded_, 1.5f, t.text_muted);
        if (auto* atlas = font_atlas()) {
            const float text_y = atlas->centered_text_y(t.text_size, bounds_.pos.y, hh);
            // 标题文字色取 Surface 角色
            atlas->append_text(list, bounds_.pos.x + 30.0f, text_y, t.text_size, title_,
                               t.text_muted);
        }
        graphics::draw_rect(list, {bounds_.pos.x, bounds_.pos.y + hh - 1.0f,
                                   bounds_.size.x, 1.0f},
                            glm::vec4{t.panel_border.r, t.panel_border.g, t.panel_border.b, 0.55f});
    }

private:
    std::string title_;
    float height_hint_ = 0.0f;
    bool expanded_ = true;
};
} // namespace xel::ui
