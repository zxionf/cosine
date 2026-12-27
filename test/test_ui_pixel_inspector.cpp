// 内嵌像素检查器纯逻辑测试：坐标系 采样窗口 面板按钮 拖动与锁定
#include "ui/debug/pixel_inspector.hpp"

#include <cstdio>

namespace
{
using namespace xel;
using namespace xel::ui::debug;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

event::InputEvent mouse(event::InputEvent::Type type, float x, float y, int button = 0)
{
    event::InputEvent e;
    e.type = type;
    e.mouse_pos = {x, y};
    e.mouse_button = button;
    return e;
}

event::InputEvent key(event::KeyCode code)
{
    event::InputEvent e;
    e.type = event::InputEvent::Type::KeyDown;
    e.key = code;
    return e;
}

void test_inspector_logic()
{
    PixelInspector inspector;
    inspector.update_surface({1280.0f, 720.0f}, 1.0f);
    check(!inspector.active(), "inspector starts inactive");

    inspector.set_active(true);
    InspectorVisual visual = inspector.visual_for_render();
    check(visual.active && visual.source_width == 40 && visual.source_height == 22,
          "default 8x sample window");
    check(visual.dest_x == 940 && visual.dest_y == 40 && visual.dest_width == 320 &&
              visual.dest_height == 176,
          "panel destination rect");

    // Follow 模式移动鼠标更新采样中心 不消费事件
    const bool consumed = inspector.handle_event(
        mouse(event::InputEvent::Type::MouseMove, 200.0f, 120.0f));
    check(!consumed, "follow move not consumed");
    visual = inspector.visual_for_render();
    check(visual.source_x == 180 && visual.source_y == 109, "follow mouse sample center");

    // 指针进入面板后保持上次采样点
    inspector.handle_event(mouse(event::InputEvent::Type::MouseMove, 1000.0f, 100.0f));
    visual = inspector.visual_for_render();
    check(visual.source_x == 180 && visual.source_y == 109, "panel hover keeps sample");

    // 点击 16x 放大按钮
    const float zoom_x = 932.0f + 8.0f + 56.0f + 4.0f + 44.0f + 4.0f + 54.0f + 4.0f +
                         3.0f * (32.0f + 4.0f) + 16.0f;
    const bool zoom_consumed = inspector.handle_event(
        mouse(event::InputEvent::Type::MouseButtonDown, zoom_x, 12.0f + 210.0f + 10.0f, 0));
    check(zoom_consumed, "zoom button consumed");
    visual = inspector.visual_for_render();
    check(visual.zoom == 16 && visual.source_width == 20 && visual.source_height == 11,
          "16x sample window");

    // 切换到 Lock 后 点击主画面选取中心 消费事件
    const bool lock_consumed = inspector.handle_event(
        mouse(event::InputEvent::Type::MouseButtonDown, 932.0f + 8.0f + 28.0f,
              12.0f + 210.0f + 10.0f, 0));
    check(lock_consumed, "lock button consumed");
    check(inspector.handle_event(
              mouse(event::InputEvent::Type::MouseButtonDown, 300.0f, 200.0f, 0)),
          "lock selection consumed");
    inspector.handle_event(mouse(event::InputEvent::Type::MouseButtonUp, 300.0f, 200.0f, 0));
    visual = inspector.visual_for_render();
    check(visual.source_x == 290 && visual.source_y == 195, "lock selection center");
    inspector.handle_event(mouse(event::InputEvent::Type::MouseMove, 400.0f, 200.0f));
    visual = inspector.visual_for_render();
    check(visual.source_x == 290 && visual.source_y == 195, "locked sample stays fixed");

    // 冻结快捷键
    check(inspector.handle_event(key(event::KeyCode::F9)), "freeze key consumed");
    check(inspector.frozen(), "freeze toggled");

    // 面板拖动
    const float panel_x = 932.0f;
    const float panel_y = 12.0f;
    check(inspector.handle_event(
              mouse(event::InputEvent::Type::MouseButtonDown, panel_x + 100.0f, panel_y + 10.0f, 0)),
          "title drag starts");
    inspector.handle_event(
        mouse(event::InputEvent::Type::MouseMove, panel_x + 80.0f, panel_y - 20.0f));
    inspector.handle_event(mouse(event::InputEvent::Type::MouseButtonUp, panel_x + 80.0f,
                                 panel_y - 20.0f, 0));
    visual = inspector.visual_for_render();
    check(visual.dest_x == 920 && visual.dest_y == 28, "panel dragged and clamped");

    // F8 关闭
    check(inspector.handle_event(key(event::KeyCode::F8)), "F8 toggles active");
    check(!inspector.active(), "inspector inactive");

    // 高 DPI 逻辑坐标换算：事件逻辑坐标乘 pixel_scale 到物理像素
    PixelInspector hidpi;
    hidpi.update_surface({1920.0f, 1080.0f}, 2.0f);
    hidpi.set_active(true);
    hidpi.handle_event(mouse(event::InputEvent::Type::MouseMove, 100.0f, 100.0f));
    visual = hidpi.visual_for_render();
    check(visual.dest_x == 1920 - 336 - 12 + 8 && visual.dest_y == 12 + 28 &&
              visual.dest_width == 320,
          "hidpi panel physical layout");
    check(visual.source_width == 40 && visual.source_height == 22,
          "hidpi sample physical size");
}
} // namespace

int main()
{
    test_inspector_logic();
    if (g_failures != 0) {
        std::fprintf(stderr, "pixel inspector tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("pixel inspector tests passed\n");
    return 0;
}
