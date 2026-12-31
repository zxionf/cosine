#include "ui/widgets/primitives/splitter.hpp"
#include "ui/widgets/primitives/label.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <utility>

namespace
{
using xel::ui::Label;
using xel::ui::Splitter;

constexpr float kEps = 1.0e-3f;

struct Fixture
{
    std::unique_ptr<Splitter> splitter;
    Label* first = nullptr;
    Label* second = nullptr;
};

Fixture make_splitter(Splitter::Orientation orientation = Splitter::Orientation::Horizontal)
{
    Fixture fixture;
    fixture.splitter = std::make_unique<Splitter>(0.0f, 0.0f, orientation);
    auto first = std::make_unique<Label>("first", 12.0f);
    auto second = std::make_unique<Label>("second", 12.0f);
    fixture.first = first.get();
    fixture.second = second.get();
    fixture.splitter->set_panes(std::move(first), std::move(second));
    return fixture;
}

// 比例模式：命中区跟着 ratio 走 拖动改 ratio
void test_ratio_mode()
{
    Fixture f = make_splitter();
    f.splitter->set_ratio(0.30f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    const float handle = xel::ui::Theme::dark().splitter_handle;
    const float usable = 1000.0f - handle;
    const float handle_x = usable * 0.30f;
    assert(f.splitter->on_mouse_down({handle_x + 1.0f, 100.0f}, 0));
    assert(f.splitter->on_mouse_move({500.0f, 100.0f}));
    assert(f.splitter->on_mouse_up({500.0f, 100.0f}, 0));
    assert(std::fabs(f.splitter->ratio() - 500.0f / usable) < kEps);
}

// 固定第一块：命中区在 280 附近（不是 ratio 默认的中间） 拖动改第一块宽度
void test_fixed_first()
{
    Fixture f = make_splitter();
    f.splitter->set_fixed_first(280.0f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(std::fabs(f.first->width() - 280.0f) < kEps);
    const float usable = 1000.0f - xel::ui::Theme::dark().splitter_handle;
    assert(std::fabs(f.second->width() - (usable - 280.0f)) < kEps);

    // 中间（ratio 默认 0.5）不应命中——这正是「拖不动」的根因
    assert(!f.splitter->on_mouse_down({500.0f, 100.0f}, 0));

    assert(f.splitter->on_mouse_down({283.0f, 100.0f}, 0));
    assert(f.splitter->on_mouse_move({400.0f, 100.0f}));
    assert(f.splitter->on_mouse_up({400.0f, 100.0f}, 0));
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(std::fabs(f.first->width() - 400.0f) < kEps);
}

// 固定第二块（属性面板）：拖动改第二块宽度 第一块弹性
void test_fixed_second()
{
    Fixture f = make_splitter();
    f.splitter->set_fixed_second(380.0f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(std::fabs(f.second->width() - 380.0f) < kEps);

    const float usable = 1000.0f - xel::ui::Theme::dark().splitter_handle;
    assert(f.splitter->on_mouse_down({usable - 380.0f + 1.0f, 100.0f}, 0));
    assert(f.splitter->on_mouse_move({500.0f, 100.0f}));
    assert(f.splitter->on_mouse_up({500.0f, 100.0f}, 0));
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(std::fabs(f.second->width() - (usable - 500.0f)) < kEps);
}

// 上下分割：固定第一块也走同一套逻辑
void test_fixed_first_vertical()
{
    Fixture f = make_splitter(Splitter::Orientation::Vertical);
    f.splitter->set_fixed_first(120.0f);
    f.splitter->arrange({{0.0f, 0.0f}, {400.0f, 600.0f}});
    assert(std::fabs(f.first->height() - 120.0f) < kEps);

    // usable = 600 - 6 = 594；手柄在 120..126
    assert(f.splitter->on_mouse_down({200.0f, 123.0f}, 0));
    assert(f.splitter->on_mouse_move({200.0f, 300.0f}));
    assert(f.splitter->on_mouse_up({200.0f, 300.0f}, 0));
    f.splitter->arrange({{0.0f, 0.0f}, {400.0f, 600.0f}});
    assert(std::fabs(f.first->height() - 300.0f) < kEps);
}

// UI-33：分配尊重子项 min_size（ratio 由 min_size 推导）
void test_min_size_is_respected()
{
    Fixture f = make_splitter();
    f.first->set_min_size({300.0f, 0.0f});
    f.second->set_min_size({500.0f, 0.0f});
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    const float usable = 1000.0f - xel::ui::Theme::dark().splitter_handle;
    assert(f.first->width() >= 300.0f - kEps);
    assert(f.second->width() >= 500.0f - kEps);
    assert(std::fabs(f.first->width() + f.second->width() - usable) < kEps);

    // 固定像素超出可用空间时被 min_size 夹住 不把另一侧挤成负数
    f.splitter->set_fixed_first(900.0f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(f.second->width() >= 500.0f - kEps);
}

// UI-33：Splitter 先 measure 再 arrange；measure 不再无视约束而返回固定推荐值
void test_measure_follows_children()
{
    Fixture f = make_splitter();
    const glm::vec2 m = f.splitter->measure({1000.0f, 200.0f});
    // 自然宽 = first 文字宽 + second 文字宽 + handle（6）；至少不是构造期的 400
    assert(m.x > 0.0f && m.x < 400.0f);
    assert(m.y <= 200.0f);
}

// UI-33：Splitter 声明 Clip 内容不溢出时 content_overflows() 为假
void test_overflow_declaration()
{
    Fixture f = make_splitter();
    assert(f.splitter->overflow() == xel::ui::Node::Overflow::Clip);
    assert(f.splitter->clips_children());
    f.splitter->arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});
    assert(!f.splitter->content_overflows());
}

void test_cursor_and_button_semantics()
{
    Fixture f = make_splitter();
    f.splitter->set_ratio(0.3f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    assert(f.splitter->cursor_at({300.0f, 100.0f}) == xel::ui::CursorShape::ResizeEW);
    assert(f.splitter->cursor_at({100.0f, 100.0f}) == xel::ui::CursorShape::Arrow);
    assert(!f.splitter->on_mouse_down({300.0f, 100.0f}, 1));

    f.splitter->set_enabled(false);
    assert(f.splitter->cursor_at({300.0f, 100.0f}) == xel::ui::CursorShape::Arrow);
    assert(!f.splitter->on_mouse_down({300.0f, 100.0f}, 0));
}

void test_vertical_cursor()
{
    Fixture f = make_splitter(Splitter::Orientation::Vertical);
    f.splitter->set_ratio(0.3f);
    f.splitter->arrange({{0.0f, 0.0f}, {300.0f, 1000.0f}});
    assert(f.splitter->cursor_at({150.0f, 300.0f}) == xel::ui::CursorShape::ResizeNS);
}
// 不变量：手柄绘制与命中都用 solve() 算出的位置 必须等于真实分界
// 历史缺陷：paint/handle_rect 用只含 ratio/fixed 的近似值 而 arrange 还要按 min_size 修正
// → 手柄画在一处、内容在另一处
void test_handle_matches_actual_split()
{
    // fixed_first 小于左 pane 的 min_size：解算结果必须被抬到 min 且手柄跟着走
    {
        Fixture f = make_splitter();
        f.first->set_min_size({260.0f, 0.0f});
        f.splitter->set_fixed_first(250.0f);
        f.splitter->arrange({{0.0f, 0.0f}, {900.0f, 300.0f}});

        const float boundary = f.first->width();
        assert(std::fabs(boundary - 260.0f) < kEps);
        assert(std::fabs(f.splitter->solved_first() - boundary) < kEps);
        // 手柄中心可命中 原 fixed 位置不可命中
        assert(f.splitter->on_mouse_down({boundary + 3.0f, 150.0f}, 0));
        f.splitter->on_mouse_up({boundary + 3.0f, 150.0f}, 0);
        assert(!f.splitter->on_mouse_down({252.0f, 150.0f}, 0));
    }

    // fixed_second 让 first 被迫高于解算意图时 同样一致
    {
        Fixture f = make_splitter();
        f.first->set_min_size({400.0f, 0.0f});
        f.splitter->set_fixed_second(700.0f);
        f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

        const float boundary = f.first->width();
        assert(std::fabs(boundary - 400.0f) < kEps);
        assert(std::fabs(f.splitter->solved_first() - boundary) < kEps);
        assert(f.splitter->cursor_at({boundary + 2.0f, 100.0f})
               == xel::ui::CursorShape::ResizeEW);
    }

    // 垂直方向同样
    {
        Fixture f = make_splitter(Splitter::Orientation::Vertical);
        f.first->set_min_size({0.0f, 300.0f});
        f.splitter->set_fixed_second(800.0f);
        f.splitter->arrange({{0.0f, 0.0f}, {400.0f, 600.0f}});

        const float boundary = f.first->height();
        assert(std::fabs(boundary - 300.0f) < kEps);
        assert(std::fabs(f.splitter->solved_first() - boundary) < kEps);
        assert(f.splitter->on_mouse_down({200.0f, boundary + 1.0f}, 0));
        f.splitter->on_mouse_up({200.0f, boundary + 1.0f}, 0);
    }
}

// 拖动写回必须已夹到可行区间：否则手柄停在指针处、内容停在上限 永久错位
void test_drag_writes_clamped_intent()
{
    Fixture f = make_splitter();
    f.second->set_min_size({500.0f, 0.0f});
    f.splitter->set_fixed_first(300.0f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    assert(f.splitter->on_mouse_down({303.0f, 100.0f}, 0));
    f.splitter->on_mouse_move({800.0f, 100.0f});
    f.splitter->on_mouse_up({800.0f, 100.0f}, 0);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    const float usable = 1000.0f - xel::ui::Theme::dark().splitter_handle;
    assert(std::fabs(f.splitter->fixed_first() - (usable - 500.0f)) < kEps);
    assert(std::fabs(f.first->width() - f.splitter->fixed_first()) < kEps);
}

// 窗口临时缩小导致不可行时 意图（ratio）不能被永久改写
void test_ratio_intent_survives_shrink()
{
    Fixture f = make_splitter();
    f.second->set_min_size({500.0f, 0.0f});
    f.splitter->set_ratio(0.5f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    f.splitter->arrange({{0.0f, 0.0f}, {600.0f, 200.0f}});  // 装不下
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}}); // 恢复
    const float usable = 1000.0f - xel::ui::Theme::dark().splitter_handle;
    assert(std::fabs(f.splitter->ratio() - 0.5f) < 1e-4f);
    assert(std::fabs(f.first->width() - (usable - 500.0f)) < kEps);
}

// 两侧最小值之和超过可用长度：不溢出、不出现负数
void test_over_constrained_panes()
{
    Fixture f = make_splitter();
    f.first->set_min_size({800.0f, 0.0f});
    f.second->set_min_size({800.0f, 0.0f});
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    assert(f.first->width() >= 0.0f);
    assert(f.second->width() >= 0.0f);
    // 总和严格等于 usable 不把溢出传给父级
    assert(std::fabs(f.first->width() + f.second->width()
                     - (1000.0f - xel::ui::Theme::dark().splitter_handle)) < kEps);
}

// 单 pane：没有分界也就没有手柄（不能画一条悬空的条）
void test_single_pane_has_no_handle()
{
    Splitter splitter(0.0f, 0.0f, Splitter::Orientation::Horizontal);
    auto only = std::make_unique<Label>("only", 12.0f);
    Label* only_ptr = only.get();
    splitter.set_panes(std::move(only), nullptr);
    splitter.arrange({{0.0f, 0.0f}, {500.0f, 200.0f}});

    assert(std::fabs(only_ptr->width() - 500.0f) < kEps);
    assert(std::fabs(splitter.solved_first() - 500.0f) < kEps);
    assert(splitter.cursor_at({250.0f, 100.0f}) == xel::ui::CursorShape::Arrow);
    assert(!splitter.on_mouse_down({250.0f, 100.0f}, 0));
}

// 手柄命中区比视觉宽度大：6px 的手柄不该难抓到
void test_handle_hit_area_is_widened()
{
    Fixture f = make_splitter();
    f.splitter->set_ratio(0.5f);
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});

    const float boundary = f.splitter->solved_first();
    // 视觉手柄 6px（boundary..boundary+6） 命中区至少 12px
    assert(f.splitter->on_mouse_down({boundary - 2.0f, 100.0f}, 0));
    f.splitter->on_mouse_up({0.0f, 0.0f}, 0);
    assert(f.splitter->on_mouse_down({boundary + 5.0f, 100.0f}, 0));
    f.splitter->on_mouse_up({0.0f, 0.0f}, 0);
    // 更远处仍是 Arrow
    assert(f.splitter->cursor_at({boundary + 40.0f, 100.0f}) == xel::ui::CursorShape::Arrow);
}

// 没在拖动时不能吞掉鼠标抬起（否则上层容器的点击语义被切断）
void test_mouse_up_not_swallowed_when_idle()
{
    Fixture f = make_splitter();
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(!f.splitter->on_mouse_up({500.0f, 100.0f}, 0));
}

// 拖动中被移除焦点：拖动状态必须复位 否则绘制一直停在拖动态
void test_focus_loss_resets_drag()
{
    Fixture f = make_splitter();
    f.splitter->arrange({{0.0f, 0.0f}, {1000.0f, 200.0f}});
    assert(f.splitter->on_mouse_down({f.splitter->solved_first() + 3.0f, 100.0f}, 0));
    f.splitter->on_focus_lost();
    // 已经退出拖动：移动不再改变分界
    const float before = f.splitter->solved_first();
    assert(!f.splitter->on_mouse_move({900.0f, 100.0f}));
    assert(std::fabs(f.splitter->solved_first() - before) < kEps);
}

} // namespace

int main()
{
    test_ratio_mode();
    test_fixed_first();
    test_fixed_second();
    test_fixed_first_vertical();
    test_min_size_is_respected();
    test_measure_follows_children();
    test_overflow_declaration();
    test_cursor_and_button_semantics();
    test_vertical_cursor();
    test_handle_matches_actual_split();
    test_drag_writes_clamped_intent();
    test_ratio_intent_survives_shrink();
    test_over_constrained_panes();
    test_single_pane_has_no_handle();
    test_handle_hit_area_is_widened();
    test_mouse_up_not_swallowed_when_idle();
    test_focus_loss_resets_drag();
    std::printf("test_ui_splitter: all passed\n");
    return 0;
}
