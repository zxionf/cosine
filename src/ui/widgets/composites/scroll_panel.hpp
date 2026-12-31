#pragma once

#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/geom/layout_metrics.hpp"
#include "ui/layout/layout_utils.hpp"
#include "ui/system/uicontext.hpp"

#include "graphics/shapes.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace xel::ui
{
// 可滚动的面板：本身只负责 Panel 表面 + 视口布局 内部唯一内容容器是 ScrollView 里的 content Vbox
// 构造尺寸作为视口 preferred_size 参与测量，内容溢出时由 ScrollView 内部滚动
class ScrollPanel : public Node
{
public:
    ScrollPanel(float x, float y, float width, float height)
    {
        set_pos(x, y);
        set_size(width, height);
        set_preferred_size({width, height});
        init();
    }

    explicit ScrollPanel(glm::vec2 size)
    {
        set_preferred_size(size);
        set_size(size);
        init();
    }

    using SurfaceStyle = Panel::SurfaceStyle;

    void set_surface_style(SurfaceStyle style)
    {
        if (style == surface_style_) return;
        surface_style_ = style;
        apply_surface_padding(ui_theme());
        mark_layout_dirty();
    }
    SurfaceStyle surface_style() const { return surface_style_; }

    NodeRole semantics_role() const override { return NodeRole::Panel; }
    bool hit_testable() const override { return true; }
    Overflow overflow() const override { return Overflow::Clip; }

    const ScrollView* scroll_view() const { return scroll_; }
    ScrollView* scroll_view() { return scroll_; }
    Vbox* content() { return content_; }
    const Vbox* content() const { return content_; }

    // 内容空间属性直接转发给唯一的 content Vbox 避免 ScrollPanel 自身再当一层 Vbox
    void set_spacing(float spacing)
    {
        if (content_ != nullptr) content_->set_spacing(spacing);
        mark_layout_dirty();
    }
    float spacing() const { return content_ != nullptr ? content_->spacing() : 0.0f; }
    void set_cross_align(Align align)
    {
        if (content_ != nullptr) content_->set_cross_align(align);
        mark_layout_dirty();
    }
    Align cross_align() const
    {
        return content_ != nullptr ? content_->cross_align() : Align::top_left();
    }
    void set_main_align(MainAlign align)
    {
        if (content_ != nullptr) content_->set_main_align(align);
        mark_layout_dirty();
    }
    MainAlign main_align() const
    {
        return content_ != nullptr ? content_->main_align() : MainAlign::Start;
    }

    // 用户内容进入 content Vbox；Node 树的 clear/detach/replace/raise 经 child_container 转发
    void add(std::unique_ptr<Node> child) override
    {
        if (content_ != nullptr) content_->add(std::move(child));
    }
    Node* child_container() override
    {
        return content_ != nullptr ? static_cast<Node*>(content_) : this;
    }

    void set_context(UIContext* context) override
    {
        Node::set_context(context);
        if (context) apply_surface_padding(context->theme());
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        if (measure_cache_hit(constraints)) return measure_cached();
        const float pad_h = padding_left() + padding_right();
        const float pad_v = padding_top() + padding_bottom();
        const glm::vec2 pref = preferred_size();
        const bool use_pref_w = pref.x > 0.0f;
        const bool use_pref_h = pref.y > 0.0f;

        const float available_w = is_bounded(constraints.x)
            ? std::max(0.0f, constraints.x - pad_h)
            : kUnbounded;
        const float content_w = use_pref_w ? std::max(0.0f, pref.x - pad_h) : available_w;
        const float viewport_h = use_pref_h ? std::max(0.0f, pref.y - pad_v) : kUnbounded;

        const glm::vec2 inner = scroll_ != nullptr
            ? scroll_->measure_content({content_w, viewport_h})
            : glm::vec2{};

        glm::vec2 result{};
        if (use_pref_w) {
            result.x = pref.x;
        } else {
            result.x = inner.x + pad_h
                     + (scroll_ != nullptr ? scroll_->reserved_scrollbar_extent(true) : 0.0f);
        }
        if (use_pref_h) {
            result.y = pref.y;
        } else {
            result.y = inner.y + pad_v
                     + (scroll_ != nullptr ? scroll_->reserved_scrollbar_extent(false) : 0.0f);
        }
        result = clamp_size(result);
        store_measure(constraints, result);
        return result;
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        if (scroll_ == nullptr) return;
        layout::arrange_child_if_needed(*scroll_, layout::content_rect(*this, slot));
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const Rect bounds{bounds_.pos, bounds_.size};
        const auto& t = ui_theme();
        const BoxStyle style = visual_style(StyleRole::Surface, Interaction{true, is_hovered(), false}.state());
        float radius = corner_radius(style.radius);
        glm::vec4 fill = style.fill;
        glm::vec4 border = style.border;
        float border_width = style.border_width;
        switch (surface_style_) {
            case SurfaceStyle::None:
                radius = 0.0f;
                fill = glm::vec4{0.0f};
                border_width = 0.0f;
                break;
            case SurfaceStyle::Flush:
                radius = 0.0f;
                fill = t.panel_bg;
                border_width = 0.0f;
                break;
            case SurfaceStyle::Chrome:
                radius = 0.0f;
                fill = t.chrome_bg;
                border_width = 0.0f;
                break;
            case SurfaceStyle::Window:
                radius = corner_radius(t.radius_medium);
                fill = t.window_bg;
                border = t.elevated_border;
                border_width = t.border;
                break;
            case SurfaceStyle::Elevated:
                radius = corner_radius(t.radius_medium);
                fill = t.elevated;
                border = t.elevated_border;
                border_width = t.border;
                break;
            case SurfaceStyle::Card:
                radius = corner_radius(t.radius);
                fill = t.panel_bg;
                border = is_hovered() ? style.border : t.panel_border;
                border_width = t.border;
                break;
        }
        const glm::vec4 rect{bounds.pos.x, bounds.pos.y, bounds.size.x, bounds.size.y};
        if (fill.a > 0.0f) graphics::draw_rounded_rect(list, rect, radius, fill);
        if (border_width > 0.0f) {
            graphics::draw_frame(list, rect, radius, border_width, border);
        }
        list.push_clip(rect);
        if (scroll_ != nullptr) scroll_->append_to(list);
        list.pop_clip();
    }

    void invalidate_measure() override
    {
        Node::invalidate_measure();
    }

private:
    void init()
    {
        set_default_padding(0.0f);

        auto box = std::make_unique<Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
        box->set_cross_align(Align::top_left());
        box->set_padding(0.0f);
        box->apply_theme_spacing(ui_theme().spacing);
        content_ = box.get();

        auto scroll = std::make_unique<ScrollView>();
        scroll_ = scroll.get();
        scroll->set_content_observer([this](Node* node) {
            content_ = dynamic_cast<Vbox*>(node);
        });
        scroll->set_content(std::move(box));
        // 内部 ScrollView 是物理子项 但公开容器 API 面向用户 content_
        Node::add(std::move(scroll));
    }

    void apply_surface_padding(const Theme& t)
    {
        if (padding_override()) return;
        const bool inset = surface_style_ == SurfaceStyle::Card
            || surface_style_ == SurfaceStyle::Panel
            || surface_style_ == SurfaceStyle::Elevated
            || surface_style_ == SurfaceStyle::Window;
        apply_theme_padding(inset ? t.padding : 0.0f);
    }

    ScrollView* scroll_ = nullptr;
    Vbox* content_ = nullptr;
    SurfaceStyle surface_style_ = SurfaceStyle::Flush;
};
} // namespace xel::ui
