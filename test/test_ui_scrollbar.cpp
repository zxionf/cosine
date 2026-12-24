#include "graphics/drawable.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "events/event.hpp"
#include "ui/input/hit_test.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/containers/vbox.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{
std::unique_ptr<xel::ui::ScrollView> make_scroll(float content_w, float content_h,
                                                 xel::ui::ScrollView::Axis axis,
                                                 xel::ui::Rect slot)
{
    auto scroll = std::make_unique<xel::ui::ScrollView>();
    scroll->set_axis(axis);
    scroll->set_content(std::make_unique<xel::ui::ColorRect>(
        0.0f, 0.0f, content_w, content_h, glm::vec4{0.3f, 0.4f, 0.5f, 1.0f}));
    scroll->measure(slot.size);
    scroll->arrange(slot);
    return scroll;
}
} // namespace

void test_shift_wheel_maps_to_horizontal()
{
    auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 300.0f, 200.0f);
    auto scroll = std::make_unique<xel::ui::ScrollView>();
    scroll->set_axis(xel::ui::ScrollView::Axis::Horizontal);
    scroll->set_content(std::make_unique<xel::ui::ColorRect>(
        0.0f, 0.0f, 1000.0f, 200.0f, glm::vec4{0.3f, 0.4f, 0.5f, 1.0f}));
    auto* raw = scroll.get();
    root->add(std::move(scroll));

    xel::ui::UISystem ui{std::move(root)};
    ui.tick();
    raw->set_scroll_mode(xel::ui::ScrollMode::Line);

    xel::event::InputEvent event;
    event.type = xel::event::InputEvent::Type::MouseScroll;
    event.mouse_pos = {100.0f, 100.0f};
    event.scroll_delta = -1.0f;
    event.mods = xel::event::Modifier::Shift;
    ui.dispatch(event);

    assert(raw->scroll_offset_x() > 0.0f);
    assert(raw->scroll_offset() == 0.0f);
    std::cout << "shift wheel horizontal ok\n";
}

void test_scrollbar_visibility_focus_and_fade()
{
    auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 200.0f, 200.0f);
    auto scroll = std::make_unique<xel::ui::ScrollView>();
    scroll->set_content(std::make_unique<xel::ui::ColorRect>(0.0f, 0.0f, 200.0f, 1000.0f,
                                                             glm::vec4{0.3f, 0.4f, 0.5f, 1.0f}));
    auto* raw = scroll.get();
    root->add(std::move(scroll));
    xel::ui::UISystem ui{std::move(root)};
    ui.tick();

    // 贴边与命中区
    const auto track = raw->scrollbar_track_rect(true);
    const auto hit = raw->scrollbar_hit_rect(true);
    assert(std::fabs(track.pos.x + track.size.x - 200.0f) < 0.01f);
    assert(std::fabs(hit.size.x - 12.0f) < 0.01f && hit.size.x > track.size.x);

    // Always 常亮
    raw->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::Always);
    raw->on_update(10.0f);
    assert(raw->scrollbar_visible(true));

    // Never 不可见且不响应滚动条命中
    raw->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::Never);
    assert(!raw->scrollbar_visible(true));
    assert(!raw->hit_test_priority({hit.pos.x + 1.0f, hit.pos.y + hit.size.y * 0.5f}));
    assert(!raw->on_mouse_down({hit.pos.x + 1.0f, hit.pos.y + hit.size.y * 0.5f}, 0));

    // OnFocus：聚焦显示 失焦延迟后淡出
    raw->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::OnFocus);
    raw->on_update(0.016f);
    assert(!raw->scrollbar_visible(true));
    raw->set_scrollbar_fade_delay(0.2f);
    raw->set_scrollbar_fade_duration(0.2f);
    raw->set_focus_within(false);
    ui.set_focus(raw);
    raw->on_update(0.016f);
    assert(raw->scrollbar_visible(true));
    const glm::vec2 view_before = raw->viewport_size();
    ui.set_focus(nullptr);
    raw->on_update(0.1f);
    assert(raw->scrollbar_visible(true)); // fade delay 内仍显示
    raw->on_update(0.35f);
    raw->on_update(0.2f);
    assert(!raw->scrollbar_visible(true));
    assert(raw->viewport_size() == view_before); // 淡出不改变布局

    // Auto：滚轮触发显示 空闲后淡出
    raw->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::Auto);
    raw->set_scroll_mode(xel::ui::ScrollMode::Line);
    raw->on_update(1.0f);
    assert(raw->on_scroll({10.0f, 10.0f}, {0.0f, -1.0f}));
    assert(raw->scrollbar_visible(true));
    raw->on_update(0.21f); // 超过 delay
    raw->on_update(0.1f);  // 处于 fade 中
    assert(raw->scrollbar_opacity() > 0.0f && raw->scrollbar_opacity() < 1.0f);
    raw->on_update(0.2f);
    assert(!raw->scrollbar_visible(true));

    // Auto：边缘 hover 重新显示
    raw->on_mouse_move({hit.pos.x + 1.0f, hit.pos.y + hit.size.y * 0.5f});
    assert(raw->scrollbar_visible(true));
    raw->on_mouse_leave();
    raw->on_update(0.3f);
    raw->on_update(0.3f);
    assert(!raw->scrollbar_visible(true));

    // 滚动条命中优先 不落到内容上
    const auto path = xel::ui::input::hit_path(raw->parent(),
                                               {hit.pos.x + 1.0f, hit.pos.y + hit.size.y * 0.5f});
    assert(!path.empty() && path.back() == raw);
}

void test_focus_within_child_shows_scrollbar()
{
    auto root = std::make_unique<xel::ui::UIRoot>(0.0f, 0.0f, 200.0f, 200.0f);
    auto scroll = std::make_unique<xel::ui::ScrollView>();
    auto body = std::make_unique<xel::ui::Vbox>(0.0f, 0.0f, 200.0f, 400.0f);
    body->set_padding(0.0f);
    body->set_min_size({200.0f, 400.0f});
    auto button = std::make_unique<xel::ui::Button>("focus me", [] {});
    auto* button_ptr = button.get();
    body->add(std::move(button));
    scroll->set_content(std::move(body));
    scroll->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::OnFocus);
    auto* raw = scroll.get();
    root->add(std::move(scroll));
    xel::ui::UISystem ui{std::move(root)};
    ui.tick();
    raw->on_update(0.016f);
    assert(!raw->scrollbar_visible(true));
    ui.set_focus(button_ptr);
    raw->on_update(0.016f);
    assert(raw->scrollbar_visible(true));
    ui.set_focus(nullptr);
}

int main()
{
    // ---------- 纵向滚动条 ----------
    {
        auto scroll = make_scroll(200.0f, 1000.0f, xel::ui::ScrollView::Axis::Vertical,
                                  {{0.0f, 0.0f}, {200.0f, 200.0f}});
        assert(scroll->scrollbar_visible(true));
        assert(!scroll->scrollbar_visible(false));

        const auto track = scroll->scrollbar_track_rect(true);
        const auto thumb = scroll->scrollbar_thumb_rect(true);

        // 几何契约：轨道贴 viewport 右/上下边 只留主题 margin
        const auto theme = xel::ui::Theme{};
        assert(track.size.x == theme.scrollbar_width);
        assert(thumb.size.x == theme.scrollbar_width);
        assert(track.pos.x + track.size.x == 200.0f - theme.scrollbar_margin);
        assert(track.pos.y == theme.scrollbar_margin);
        assert(track.pos.y + track.size.y == 200.0f - theme.scrollbar_margin);
        assert(track.size.x > 0.0f);
        assert(thumb.size.y >= 20.0f);
        assert(thumb.size.y <= track.size.y);
        assert(thumb.pos.y >= track.pos.y - 0.01f);
        assert(thumb.pos.y + thumb.size.y <= track.pos.y + track.size.y + 0.01f);

        // 拖动滑块：向下拖到底 offset 到达最大值
        const glm::vec2 start{thumb.pos.x + thumb.size.x * 0.5f, thumb.pos.y + thumb.size.y * 0.5f};
        assert(scroll->on_mouse_down(start, 0));
        assert(scroll->scroll_offset() == 0.0f);
        assert(!scroll->on_scroll({10.0f, 10.0f}, {0.0f, 1.0f}));
        assert(scroll->on_mouse_move({start.x, start.y + 500.0f}));
        assert(scroll->scroll_offset() > 0.0f);
        // 纵向滚动条占用宽度 viewport 高度仍是 200 → 最大滚动 800
        assert(std::fabs(scroll->scroll_offset() - 800.0f) < 0.5f);
        assert(scroll->on_mouse_up({start.x, start.y + 500.0f}, 0));
        assert(!scroll->on_scroll({10.0f, 10.0f}, {0.0f, -1.0f}));

        // 抬起后移动不再改变 offset
        scroll->set_scroll_offset({0.0f, 0.0f});
        assert(!scroll->on_mouse_move({start.x, start.y + 100.0f}));
        assert(scroll->scroll_offset() == 0.0f);
    }

    // ---------- 轨道翻页 ----------
    {
        auto scroll = make_scroll(200.0f, 1000.0f, xel::ui::ScrollView::Axis::Vertical,
                                  {{0.0f, 0.0f}, {200.0f, 200.0f}});
        const auto track = scroll->scrollbar_track_rect(true);
        const auto thumb = scroll->scrollbar_thumb_rect(true);
        // 点击滑块下方 → 向下翻页
        assert(scroll->on_mouse_down({track.pos.x + 1.0f, thumb.pos.y + thumb.size.y + 10.0f}, 0));
        assert(scroll->scroll_offset() > 0.0f);
        scroll->set_scroll_offset({0.0f, 1000.0f});
        // 点击滑块上方 → 向上翻页
        assert(scroll->on_mouse_down({track.pos.x + 1.0f, track.pos.y + 1.0f}, 0));
        assert(scroll->scroll_offset() < 800.0f);
    }

    // ---------- 双轴滚动条 ----------
    {
        auto scroll = make_scroll(1000.0f, 1000.0f, xel::ui::ScrollView::Axis::Both,
                                  {{0.0f, 0.0f}, {200.0f, 200.0f}});
        assert(scroll->scrollbar_visible(true));
        assert(scroll->scrollbar_visible(false));

        const auto h_thumb = scroll->scrollbar_thumb_rect(false);
        const glm::vec2 start{h_thumb.pos.x + h_thumb.size.x * 0.5f, h_thumb.pos.y + h_thumb.size.y * 0.5f};
        assert(scroll->on_mouse_down(start, 0));
        assert(scroll->on_mouse_move({start.x + 400.0f, start.y}));
        // Overlay 默认滚动条不占布局 viewport：1000 - 200 = 800
        assert(std::fabs(scroll->scroll_offset_x() - 800.0f) < 1.5f);
        assert(scroll->scroll_offset() == 0.0f);
    }

    // ---------- 内容未溢出时不显示滚动条 ----------
    {
        auto scroll = make_scroll(100.0f, 100.0f, xel::ui::ScrollView::Axis::Vertical,
                                  {{0.0f, 0.0f}, {200.0f, 200.0f}});
        assert(!scroll->scrollbar_visible(true));
        assert(!scroll->scrollbar_visible(false));
        assert(!scroll->on_mouse_down({190.0f, 100.0f}, 0));
    }

    // ---------- 绘制不崩溃且产生批次 ----------
    {
        auto scroll = make_scroll(200.0f, 1000.0f, xel::ui::ScrollView::Axis::Vertical,
                                  {{0.0f, 0.0f}, {200.0f, 200.0f}});
        xel::graphics::DrawList list;
        list.set_full_clip({0.0f, 0.0f, 200.0f, 200.0f});
        scroll->append_to(list);
        assert(!list.batches().empty());
    }

    test_shift_wheel_maps_to_horizontal();
    test_scrollbar_visibility_focus_and_fade();
    test_focus_within_child_shows_scrollbar();

    std::cout << "ui scrollbar tests passed\n";
    return 0;
}
