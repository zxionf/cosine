#include "ui/layout/scroll_state.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace xel;

namespace
{
bool near(float a, float b)
{
    return std::fabs(a - b) < 0.01f;
}

void test_clamps_to_range()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f); // max = 300
    assert(near(s.max_offset(), 300.0f));
    s.jump_to(500.0f);
    assert(near(s.offset(), 300.0f));
    s.jump_to(-50.0f);
    assert(near(s.offset(), 0.0f));
    std::printf("clamp ok\n");
}

void test_jump_syncs_target()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.jump_to(120.0f);
    assert(near(s.offset(), 120.0f));
    assert(near(s.target(), 120.0f));
    std::printf("jump syncs target ok\n");
}

void test_smooth_reaches_target()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.set_smoothing(0.1f);
    s.scroll_by(200.0f, false);
    assert(near(s.offset(), 0.0f)); // 还没更新
    assert(near(s.target(), 200.0f));

    // 多帧逼近
    for (int i = 0; i < 200; ++i) s.update(0.016f);
    assert(near(s.offset(), 200.0f));
    std::printf("smooth reaches target ok\n");
}

void test_immediate_scroll()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.scroll_by(80.0f, true);
    assert(near(s.offset(), 80.0f));
    assert(near(s.target(), 80.0f));
    std::printf("immediate scroll ok\n");
}

void test_range_shrink_reclamps()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.jump_to(300.0f);
    s.set_range(100.0f, 200.0f); // max 变成 100
    assert(near(s.offset(), 100.0f));
    assert(near(s.target(), 100.0f));
    std::printf("range shrink reclamps ok\n");
}

void test_not_scrollable_resets()
{
    ui::ScrollState s;
    s.set_range(400.0f, 200.0f);
    assert(!s.scrollable());
    s.jump_to(50.0f);
    assert(near(s.offset(), 0.0f));
    assert(!s.update(0.016f));
    std::printf("not scrollable ok\n");
}

// 滚轮按步长换算；到边界返回 false 让外层容器接手
void test_wheel_step_and_edges()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.set_steps(40.0f, 24.0f);

    // 已在顶端继续往上滚（steps 为负）：目标不变 返回 false
    assert(!s.wheel(-1.0f));
    assert(near(s.target(), 0.0f));

    // Smooth：往下一格 40px 只改目标
    assert(s.wheel(1.0f));
    assert(near(s.target(), 40.0f));
    assert(near(s.offset(), 0.0f));

    // Line：用 line_step 且立即到位
    s.set_mode(ui::ScrollMode::Line);
    s.jump_to(0.0f);
    assert(s.wheel(1.0f));
    assert(near(s.offset(), 24.0f));
    std::printf("wheel step and edges ok\n");
}

// 像素对齐：内容定位与行绘制共用一个取整口径
void test_snapped_offset()
{
    ui::ScrollState s;
    s.set_range(100.0f, 400.0f);
    s.jump_to(60.4f);
    assert(near(s.offset(), 60.4f));
    assert(near(s.snapped_offset(), 60.0f));
    std::printf("snapped offset ok\n");
}
} // namespace

int main()
{
    test_clamps_to_range();
    test_jump_syncs_target();
    test_smooth_reaches_target();
    test_immediate_scroll();
    test_range_shrink_reclamps();
    test_not_scrollable_resets();
    test_wheel_step_and_edges();
    test_snapped_offset();
    std::printf("scroll state tests passed\n");
    return 0;
}
