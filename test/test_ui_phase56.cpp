// 阶段 5.6：ScrollPanel padding / Node* 转发 / UI 间距 token / 滚动条宽度与命中区策略
#include "ui/scroll/scroll_bar.hpp"
#include "ui/scroll/scroll_bar_style.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/views/list_view.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>

namespace
{
using namespace xel;

bool near(float a, float b)
{
    return std::fabs(a - b) < 0.01f;
}

ui::ColorRect* add_rect(ui::Node& parent, float w, float h)
{
    auto rect = std::make_unique<ui::ColorRect>(0.0f, 0.0f, w, h, glm::vec4{1.0f});
    ui::ColorRect* raw = rect.get();
    parent.add(std::move(rect));
    return raw;
}

class TestList final : public ui::ListView
{
public:
    explicit TestList(std::size_t count) : count_(count) {}
    std::size_t item_count() const override { return count_; }
    void draw_row(graphics::DrawList&, std::size_t, ui::Rect, bool) const override {}
    ui::Rect exposed_track() const { return scrollbar_track(); }
    ui::Rect exposed_hit() const { return scrollbar_hit_rect(); }
    float exposed_reserved() const { return scrollbar_width(); }

private:
    std::size_t count_;
};

void test_scroll_panel_padding_follows_padding_token()
{
    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 300.0f, 300.0f);
    auto panel = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, 200.0f, 200.0f);
    panel->set_surface_style(ui::ScrollPanel::SurfaceStyle::Card);
    auto explicit_panel = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, 200.0f, 200.0f);
    explicit_panel->set_surface_style(ui::ScrollPanel::SurfaceStyle::Card);
    explicit_panel->set_padding(3.0f);
    ui::ScrollPanel* panel_ptr = panel.get();
    ui::ScrollPanel* explicit_ptr = explicit_panel.get();
    root->add(std::move(panel));
    root->add(std::move(explicit_panel));

    ui::Theme custom = ui::Theme::dark();
    custom.padding = 11.0f;
    root->set_theme(custom);
    root->layout();

    assert(near(panel_ptr->padding().left, 11.0f));
    assert(near(explicit_ptr->padding().left, 3.0f));

    custom.padding = 15.0f;
    root->set_theme(custom);
    root->layout();
    assert(near(panel_ptr->padding().left, 15.0f));
    assert(near(explicit_ptr->padding().left, 3.0f));
}

void test_scroll_panel_node_forwarding()
{
    ui::ScrollPanel panel(0.0f, 0.0f, 200.0f, 200.0f);
    panel.set_padding(0.0f);
    ui::Node* base = &panel;
    ui::ScrollView* scroll = panel.scroll_view();

    ui::ColorRect* first = add_rect(*base, 10.0f, 10.0f);
    ui::ColorRect* second = add_rect(*base, 20.0f, 20.0f);
    assert(panel.content()->child_count() == 2);
    assert(panel.content()->child_at(0) == first);
    assert(panel.content()->child_at(1) == second);

    std::unique_ptr<ui::Node> detached = base->detach_child(0);
    assert(detached.get() == first);
    assert(panel.content()->child_count() == 1);
    assert(panel.content()->child_at(0) == second);

    auto replacement = std::make_unique<ui::ColorRect>(0.0f, 0.0f, 30.0f, 30.0f,
                                                      glm::vec4{1.0f});
    ui::ColorRect* replacement_ptr = replacement.get();
    base->replace_child(0, std::move(replacement));
    assert(panel.content()->child_count() == 1);
    assert(panel.content()->child_at(0) == replacement_ptr);
    assert(replacement_ptr->parent() == panel.content());

    ui::ColorRect* third = add_rect(*base, 40.0f, 40.0f);
    base->raise_child(replacement_ptr);
    assert(panel.content()->child_at(1) == replacement_ptr);
    assert(panel.content()->child_at(0) == third);

    base->clear_children();
    assert(panel.content()->child_count() == 0);
    assert(panel.scroll_view() == scroll);
    assert(panel.child_count() == 1);
    assert(panel.child_at(0) == scroll);
}

void test_scrollbar_geometry_and_list_hit_area()
{
    ui::Theme theme = ui::Theme::dark();
    theme.scrollbar_width = 6.0f;
    theme.scrollbar_margin = 4.0f;
    theme.scrollbar_hit_width = 16.0f;
    theme.scrollbar_min_thumb = 10.0f;
    ui::ScrollBarStyle style = ui::make_scrollbar_style(theme);
    assert(near(style.width, 6.0f) && near(style.margin, 4.0f) && near(style.hit_width, 16.0f));

    // hit_width 小于视觉宽度时收敛到视觉宽度
    theme.scrollbar_hit_width = 2.0f;
    style = ui::make_scrollbar_style(theme);
    assert(near(style.hit_width, 6.0f));
    theme.scrollbar_hit_width = 16.0f;

    const ui::ScrollBarGeometry geometry = ui::ScrollBarGeometry::resolve(
        {{0.0f, 0.0f}, {200.0f, 100.0f}}, 100.0f, 400.0f, 0.0f, 300.0f, true, false,
        ui::make_scrollbar_style(theme));
    assert(near(geometry.track.pos.x, 190.0f));
    assert(near(geometry.track.pos.y, 4.0f));
    assert(near(geometry.track.size.x, 6.0f));
    assert(near(geometry.track.size.y, 92.0f));
    assert(near(geometry.hit_track.pos.x, 180.0f));
    assert(near(geometry.hit_track.size.x, 16.0f));
    assert(near(geometry.hit_track.pos.y, 4.0f));
    assert(near(geometry.hit_track.size.y, 92.0f));

    // ScrollView：margin/hit_width 与 Reserve/stuff gutter 一致扣除 width + margin
    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 200.0f, 100.0f);
    root->set_theme(theme);
    auto scroll = std::make_unique<ui::ScrollView>();
    scroll->set_content(std::make_unique<ui::ColorRect>(0.0f, 0.0f, 200.0f, 400.0f,
                                                        glm::vec4{1.0f}));
    ui::ScrollView* scroll_ptr = scroll.get();
    root->add(std::move(scroll));
    ui::UISystem ui{std::move(root)};
    ui.tick();
    assert(scroll_ptr->scrollbar_visible(true));
    const ui::Rect track = scroll_ptr->scrollbar_track_rect(true);
    const ui::Rect hit = scroll_ptr->scrollbar_hit_rect(true);
    assert(near(track.pos.x, 190.0f) && near(track.size.x, 6.0f));
    assert(near(track.pos.y, 4.0f) && near(track.size.y, 92.0f));
    assert(near(hit.pos.x, 180.0f) && near(hit.size.x, 16.0f));
    assert(scroll_ptr->hit_test_priority({181.0f, 8.0f}));
    assert(scroll_ptr->on_mouse_down({181.0f, 8.0f}, 0));

    scroll_ptr->set_scrollbar_placement(ui::ScrollbarPlacement::Reserve);
    ui.tick();
    assert(near(scroll_ptr->viewport_size().x, 190.0f)); // 200 - (width 6 + margin 4)
    scroll_ptr->set_stable_gutter(true);
    ui.tick();
    assert(near(scroll_ptr->viewport_size().x, 190.0f));

    // ListView 共用同一命中区策略：hit_width 内、视觉轨道之外也能按住滑块/翻页
    TestList list(50);
    list.set_row_height(20.0f);
    list.set_padding(0.0f);
    list.arrange({{0.0f, 0.0f}, {200.0f, 100.0f}});
    // 没有 context 时用默认主题；这里先用默认主题验证 hit 宽于 track
    const ui::Rect list_track = list.exposed_track();
    const ui::Rect list_hit = list.exposed_hit();
    assert(list_hit.size.x > list_track.size.x);
    const float x = list_hit.pos.x + 1.0f;
    assert(list.on_mouse_down({x, list_track.pos.y + 4.0f}, 0));
    list.on_mouse_up({x, list_track.pos.y + 4.0f}, 0);
    assert(near(list.exposed_reserved(), ui::Theme{}.scrollbar_width));
}

void test_density_and_scrollbar_tokens()
{
    ui::Theme compact = ui::Theme::dark().with_density(ui::Density::Compact);
    ui::Theme normal = ui::Theme::dark().with_density(ui::Density::Normal);
    assert(compact.padding < normal.padding);
    assert(compact.scrollbar_width < normal.scrollbar_width);
    assert(compact.scrollbar_hit_width < normal.scrollbar_hit_width);
    const ui::ScrollBarStyle compact_style = ui::make_scrollbar_style(compact);
    assert(compact_style.hit_width >= compact_style.width);
}
} // namespace

int main()
{
    test_scroll_panel_padding_follows_padding_token();
    test_scroll_panel_node_forwarding();
    test_scrollbar_geometry_and_list_hit_area();
    test_density_and_scrollbar_tokens();
    std::printf("ui phase56 tests passed\n");
    return 0;
}
