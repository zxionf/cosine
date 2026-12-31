#pragma once

#include "graphics/shapes.hpp"
#include "ui/geom/rect.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include <utility>

namespace xel::editor
{
// 预览区容器：可选工具条（头部）+ 主体 + 固定高度标尺
// `Vbox` 没有弹性子项 而预览必须跟随窗口拉伸 所以这里手写纵向排布
class PreviewPane : public xel::ui::Node
{
public:
    PreviewPane(std::unique_ptr<xel::ui::Node> main, std::unique_ptr<xel::ui::Node> footer,
                float footer_height)
        : footer_height_(std::max(0.0f, footer_height))
    {
        // 子项存储归基类私有 这里用 adopt（自动设 parent/context）
        if (main) {
            main_ = main.get();
            adopt(std::move(main));
        }
        if (footer) {
            footer_ = footer.get();
            adopt(std::move(footer));
        }
    }

    xel::ui::Node* main() const { return main_; }
    xel::ui::Node* footer() const { return footer_; }
    xel::ui::Node* header() const { return header_; }

    // 头部工具条：高度固定 不参与主体伸缩
    void set_header(std::unique_ptr<xel::ui::Node> header, float height)
    {
        header_ = header.get();
        header_height_ = std::max(0.0f, height);
        if (header) adopt(std::move(header));
        mark_layout_dirty();
    }

    // 标尺显隐：隐藏时主体占满剩余高度
    void set_footer_visible(bool visible)
    {
        footer_visible_ = visible;
        mark_layout_dirty();
    }
    bool footer_visible() const { return footer_visible_; }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        const float width =
            std::isfinite(constraints.x) && constraints.x > 0.0f ? constraints.x : 320.0f;
        const float height =
            std::isfinite(constraints.y) && constraints.y > 0.0f ? constraints.y : 240.0f;
        return clamp_size({width, height});
    }

    void arrange(xel::ui::Rect slot) override
    {
        set_geometry(slot);

        const float header_h = header_ != nullptr ? std::min(header_height_, slot.size.y) : 0.0f;
        const float footer_h = footer_visible_ && footer_ != nullptr
            ? std::min(footer_height_, std::max(0.0f, slot.size.y - header_h))
            : 0.0f;
        const float main_h = std::max(0.0f, slot.size.y - header_h - footer_h);

        if (header_ != nullptr) {
            header_->arrange({{slot.pos.x, slot.pos.y}, {slot.size.x, header_h}});
        }
        main_->arrange({{slot.pos.x, slot.pos.y + header_h}, {slot.size.x, main_h}});
        if (footer_ != nullptr) {
            footer_->set_visible(footer_visible_);
            footer_->arrange(
                {{slot.pos.x, slot.pos.y + header_h + main_h}, {slot.size.x, footer_h}});
        }
    }

    void paint(ui::PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        if (header_ != nullptr && header_->visible()) {
            const ui::Rect hb = header_->bounds();
            graphics::draw_rect(list, {hb.pos.x, hb.pos.y, hb.size.x, hb.size.y},
                                ctx.theme.chrome_bg);
            graphics::draw_rect(list, {hb.pos.x, hb.pos.y + hb.size.y - 1.0f, hb.size.x, 1.0f},
                                ctx.theme.panel_border);
            header_->append_to(list);
        }
        main_->append_to(list);
        if (footer_ != nullptr && footer_visible_) footer_->append_to(list);
    }

private:
    xel::ui::Node* main_ = nullptr;
    xel::ui::Node* footer_ = nullptr;
    xel::ui::Node* header_ = nullptr;
    float footer_height_ = 0.0f;
    float header_height_ = 0.0f;
    bool footer_visible_ = true;
};
} // namespace xel::editor
