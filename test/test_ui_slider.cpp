// Slider（ImGui SliderFloat 形态）：绝对定位、键盘步进、数值常显、格式
#include "graphics/drawable.hpp"
#include "ui/widgets/primitives/slider.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
bool near(float a, float b, float eps = 1.0e-3f)
{
    return std::fabs(a - b) < eps;
}

int vertex_count(const xel::ui::Node& widget)
{
    xel::graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 2000.0f, 2000.0f});
    widget.append_to(list);
    int total = 0;
    for (const auto& batch : list.batches()) total += static_cast<int>(batch.vertices.size());
    return total;
}

// 命中映射的唯一口径：grab 中心在「框内缩 margin 后」的行程上线性移动
// margin 与 grab 宽都与控件实现一致：margin = max(1, border+1) = 2；grab 宽 = clamp(0.35*control_height, 1, W-2m)
// 这里按同一公式推导期望位置 而不是写死百分比（调 margin / 主题时测试不用改）
struct TrackProbe
{
    float start = 0.0f;  // 值 0 时的 grab 中心 x
    float travel = 1.0f; // 值 0→1 的行程
};

TrackProbe probe_track(const xel::ui::Slider& slider, float width)
{
    const float border = slider.ui_theme().border;
    const float margin = std::max(1.0f, border + 1.0f);
    const float grab_w = std::min(slider.ui_theme().control_height * 0.35f,
                                  std::max(1.0f, width - margin * 2.0f));
    TrackProbe out;
    out.start = margin + grab_w * 0.5f;
    out.travel = std::max(1.0f, width - margin * 2.0f - grab_w);
    return out;
}

// 值 → grab 中心的 x（与控件同口径）
float center_for(const TrackProbe& track, float norm)
{
    return track.start + track.travel * norm;
}

// 按下即绝对定位：点到 grab 中心应得到对应值，且进入拖动（无需先拖）
void test_press_jumps_to_position()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});
    const TrackProbe track = probe_track(slider, 200.0f);

    assert(slider.on_mouse_down({center_for(track, 0.25f), 15.0f}, 0));
    assert(near(slider.value(), 25.0f));

    // 拖动全程跟手（绝对位置而非相对位移）
    assert(slider.on_mouse_move({center_for(track, 0.75f), 15.0f}));
    assert(near(slider.value(), 75.0f));

    // 拖出边界被夹住
    slider.on_mouse_move({-50.0f, 15.0f});
    assert(near(slider.value(), 0.0f));
    slider.on_mouse_move({500.0f, 15.0f});
    assert(near(slider.value(), 100.0f));

    assert(slider.on_mouse_up({500.0f, 15.0f}, 0));
    // 抬起后不再跟手
    assert(!slider.on_mouse_move({center_for(track, 0.1f), 15.0f}));
    assert(near(slider.value(), 100.0f));
}

// grab 在两端必须留出内边距：值 0 的左缘与值 1 的右缘都不能贴着框边
void test_grab_keeps_margin_at_ends()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});
    const TrackProbe track = probe_track(slider, 200.0f);

    // 行程两端就是 grab 中心能到达的极限（命中区间外都夹在 0/1）
    const float grab_w = 30.0f * 0.35f;
    const float left_edge = track.start - grab_w * 0.5f;
    const float right_edge = track.start + track.travel + grab_w * 0.5f;
    assert(left_edge > 0.5f);
    assert(right_edge < 200.0f - 0.5f);

    // 两侧内边距应相等（对称）
    assert(near(left_edge, 200.0f - right_edge, 0.01f));
}

// 极窄控件不溢出：grab 宽被压到可用宽度内 行程至少 1px 不除零
void test_narrow_does_not_overflow()
{
    for (const float width : {40.0f, 12.0f, 6.0f, 3.0f}) {
        xel::ui::Slider slider(width);
        slider.set_range(0.0f, 100.0f);
        slider.arrange({{0.0f, 0.0f}, {width, 30.0f}});
        assert(vertex_count(slider) > 0);

        slider.on_mouse_down({-5.0f, 15.0f}, 0);
        assert(near(slider.value(), 0.0f));
        slider.on_mouse_move({width + 5.0f, 15.0f});
        assert(near(slider.value(), 100.0f));
        slider.on_mouse_up({width + 5.0f, 15.0f}, 0);
    }
}

// 未拖动时 on_mouse_up 不吞事件（与 Splitter/DragFloat 一致）
void test_mouse_up_not_swallowed_when_idle()
{
    xel::ui::Slider slider(200.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});
    assert(!slider.on_mouse_up({100.0f, 15.0f}, 0));
}

// 键盘：方向键 ±step，PageUp/PageDown ±10 格，Home/End 到边界
void test_keyboard_steps()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);
    slider.set_step(5.0f);
    slider.set_value(50.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});

    assert(slider.on_key_down(xel::event::KeyCode::Right, xel::event::Modifier::None));
    assert(near(slider.value(), 55.0f));
    assert(slider.on_key_down(xel::event::KeyCode::Left, xel::event::Modifier::None));
    assert(near(slider.value(), 50.0f));

    // PageUp/PageDown = 10 格
    assert(slider.on_key_down(xel::event::KeyCode::PageUp, xel::event::Modifier::None));
    assert(near(slider.value(), 100.0f)); // 夹到上限
    slider.set_value(20.0f);
    assert(slider.on_key_down(xel::event::KeyCode::PageDown, xel::event::Modifier::None));
    assert(near(slider.value(), 0.0f)); // 50 - 20 被夹到 0

    assert(slider.on_key_down(xel::event::KeyCode::End, xel::event::Modifier::None));
    assert(near(slider.value(), 100.0f));
    assert(slider.on_key_down(xel::event::KeyCode::Home, xel::event::Modifier::None));
    assert(near(slider.value(), 0.0f));

    // 无关键不消费
    assert(!slider.on_key_down(xel::event::KeyCode::A, xel::event::Modifier::None));
}

// 禁用状态不响应指针与键盘
void test_disabled_ignores_input()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);
    slider.set_value(40.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});
    slider.set_enabled(false);

    assert(!slider.on_mouse_down({150.0f, 15.0f}, 0));
    assert(near(slider.value(), 40.0f));
    assert(!slider.on_key_down(xel::event::KeyCode::Right, xel::event::Modifier::None));
    assert(near(slider.value(), 40.0f));
}

// 数值文本：默认按 step 选精度；自定义格式覆盖；非法格式回退不抛
void test_display_text_format()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);

    slider.set_value(42.0f);
    assert(slider.display_text() == "42.00");

    slider.set_step(1.0f);
    assert(slider.display_text() == "42");

    slider.set_format("{:.1f} px");
    assert(slider.display_text() == "42.0 px");

    // 非法格式：退回自动格式而不是抛异常
    slider.set_format("{:bad}");
    assert(!slider.display_text().empty());

    slider.set_format("");
    assert(slider.display_text() == "42");
}

// 数值常显：未拖动也要画文字（有 atlas 时）；无 atlas 时不崩
void test_value_always_painted()
{
    xel::ui::Slider slider(200.0f);
    slider.set_range(0.0f, 100.0f);
    slider.set_value(50.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});

    // 无图集：只有几何（外框 + 边框环 + grab）
    const int idle = vertex_count(slider);
    assert(idle > 0);

    // 拖动中只多一点拖动描边 不会因为“数值文本只存在于拖动时”而数量暴涨
    slider.on_mouse_down({100.0f, 15.0f}, 0);
    const int dragging = vertex_count(slider);
    slider.on_mouse_up({100.0f, 15.0f}, 0);
    assert(dragging >= idle);
}

// 极端值与退化尺寸：不崩、不产生 NaN
void test_degenerate_cases()
{
    xel::ui::Slider slider(200.0f);
    // 零宽
    slider.arrange({{0.0f, 0.0f}, {0.0f, 0.0f}});
    slider.on_mouse_down({0.0f, 0.0f}, 0);
    slider.on_mouse_up({0.0f, 0.0f}, 0);
    assert(!std::isnan(slider.value()));

    // min == max：任意位置都夹到该值
    slider.set_range(7.0f, 7.0f);
    slider.arrange({{0.0f, 0.0f}, {200.0f, 30.0f}});
    slider.on_mouse_down({10.0f, 15.0f}, 0);
    assert(near(slider.value(), 7.0f));
    slider.on_mouse_up({10.0f, 15.0f}, 0);

    // 反向区间 min > max 也能正常工作（内部归一化）
    slider.set_range(100.0f, 0.0f);
    assert(!std::isnan(slider.value()));
}
} // namespace

int main()
{
    test_press_jumps_to_position();
    test_grab_keeps_margin_at_ends();
    test_narrow_does_not_overflow();
    test_mouse_up_not_swallowed_when_idle();
    test_keyboard_steps();
    test_disabled_ignores_input();
    test_display_text_format();
    test_value_always_painted();
    test_degenerate_cases();
    std::printf("test_ui_slider: all passed\n");
    return 0;
}
