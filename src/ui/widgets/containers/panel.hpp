#pragma once

#include "graphics/shapes.hpp"

#include "ui/style/theme.hpp"
#include "ui/system/uicontext.hpp"
#include "ui/widgets/containers/vbox.hpp"

namespace xel::ui
{
class Panel : public Vbox
{
public:
    Panel(float x, float y, float width, float height)
        : Vbox(x, y, width, height)
    {
        set_default_padding(0.0f);
        apply_theme_spacing(ui_theme().spacing);
    }

    // Flush：docked / 贴边表面 直角无边框无外围 padding
    // Chrome：菜单栏/工具栏/状态栏 贴边但换 chrome 底色
    // Card：卡片 4px 圆角 + 细边框 + 主题内边距
    // Elevated / Window：浮起层 6px 圆角 + 细边框
    enum class SurfaceStyle
    {
        None,
        Flush,
        Chrome,
        Card,
        Panel = Card,
        Elevated,
        Window,
    };

    void set_surface_style(SurfaceStyle style)
    {
        if (style == surface_style_) return;
        surface_style_ = style;
        apply_surface_padding(ui_theme());
        mark_layout_dirty();
    }
    SurfaceStyle surface_style() const { return surface_style_; }
    explicit Panel(glm::vec2 size) : Panel(0.0f, 0.0f, size.x, size.y) {}

    void set_context(UIContext* context) override
    {
        Node::set_context(context);
        if (context) {
            apply_surface_padding(context->theme());
            apply_theme_spacing(context->theme().spacing);
        }
    }

    bool hit_testable() const override { return true; }
    // append_to 已把子项裁剪到自身 bounds；命中必须同步裁剪 否则不可见的子项仍可点击
    Overflow overflow() const override { return Overflow::Clip; }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();
        const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        // hover 统一走 Interaction + Surface:Hovered
        const BoxStyle style = visual_style(StyleRole::Surface,
                                            Interaction{true, is_hovered(), false}.state());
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

        if (fill.a > 0.0f) graphics::draw_rounded_rect(list, bounds, radius, fill);
        if (border_width > 0.0f) {
            graphics::draw_frame(list, bounds, radius, border_width, border);
        }

        list.push_clip(bounds);
        Vbox::paint(ctx);
        list.pop_clip();
    }
private:
    void apply_surface_padding(const Theme& t)
    {
        if (padding_override()) return;
        const bool inset = surface_style_ == SurfaceStyle::Card
            || surface_style_ == SurfaceStyle::Panel
            || surface_style_ == SurfaceStyle::Elevated
            || surface_style_ == SurfaceStyle::Window;
        apply_theme_padding(inset ? t.padding : 0.0f);
    }

    SurfaceStyle surface_style_ = SurfaceStyle::Flush;
};
} // namespace xel::ui
