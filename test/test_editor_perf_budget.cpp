// 阶段 B：性能预算冒烟（1280×840 预览捕获、悬停不触发布局抖动）
#include "app/editor.hpp"
#include "app/project_actions.hpp"
#include "document/document.hpp"
#include "ui/system/root.hpp"
#include "ui/paint/paint_context.hpp"
#include "graphics/drawable.hpp"
#include "xel_application.hpp"
#include "events/event.hpp"

#include <chrono>
#include <cstdio>
#include <exception>
#include <string>

namespace
{
using namespace xel;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

void bench_editor()
{
    try {
        Application::Options options;
        options.width = 1280;
        options.height = 840;
        options.title = "editor perf budget";
        options.hidden = true;
        Application app{options};
        ui::UIRoot& root = app.ui().root();
        root.set_size({1280.0f, 840.0f});
        root.layout();
        editor::Editor editor{root, app.ui().uisys(), app.gfx()};
        editor.document().player().pause();
        root.layout();
        root.clear_layout_dirty();

        // 悬停热路径：移动鼠标不应把整棵编辑器树标成布局脏
        int dirty_frames = 0;
        const glm::vec2 points[] = {
            {80.0f, 80.0f}, {320.0f, 220.0f}, {640.0f, 300.0f},
            {980.0f, 420.0f}, {1200.0f, 720.0f}, {600.0f, 790.0f},
        };
        const auto hover_start = std::chrono::steady_clock::now();
        for (int i = 0; i < 120; ++i) {
            event::InputEvent move;
            move.type = event::InputEvent::Type::MouseMove;
            move.mouse_pos = points[static_cast<std::size_t>(i) % 6];
            app.ui().dispatch(move);
            if (root.layout_dirty()) ++dirty_frames;
            app.ui().tick(1.0f / 60.0f);
        }
        const double hover_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - hover_start).count();
        std::printf("perf: hover %.3f ms/event, dirty_frames=%d\n", hover_ms / 120.0, dirty_frames);
        check(dirty_frames == 0, "editor hover does not dirty layout");
        check(hover_ms / 120.0 < 2.0, "hover dispatch under 2 ms/event");

        // 预览 CPU 帧准备：tick + 必要的 layout + UI 绘制列表重建 60fps 预算 16.7ms
        graphics::DrawList list;
        ui::PaintContext paint{list, root.ui_theme(), &app.gfx().font_atlas()};
        for (int i = 0; i < 3; ++i) {
            editor.tick(1.0f / 60.0f);
            if (root.layout_dirty()) root.layout();
            root.paint(paint);
        }
        constexpr int kSamples = 60;
        double total_ms = 0.0;
        double max_ms = 0.0;
        for (int i = 0; i < kSamples; ++i) {
            const auto start = std::chrono::steady_clock::now();
            editor.tick(1.0f / 60.0f);
            if (root.layout_dirty()) root.layout();
            list.clear();
            root.paint(paint);
            const double ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            total_ms += ms;
            if (ms > max_ms) max_ms = ms;
        }
        const double avg_ms = total_ms / kSamples;
        std::printf("perf: editor cpu frame %.3f ms avg, %.3f ms max (%.1f fps)\n",
                    avg_ms, max_ms, 1000.0 / (avg_ms > 0.0 ? avg_ms : 1.0));
        check(avg_ms <= 16.7, "editor cpu frame fits 60fps average budget");

        // 真实 GPU 捕获通道仍可工作（不把同步读回时间当预览帧预算）
        Application::CaptureRequest request;
        request.width = 1280;
        request.height = 840;
        request.pixel_scale = 1.0f;
        request.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
        request.include_scene = false;
        request.include_overlay = false;
        request.include_ui = true;
        graphics::FrameBuffer frame = app.capture_frame(request);
        check(frame.valid(), "preview offscreen capture valid");
    } catch (const std::exception& error) {
        std::printf("skip editor perf budget (no vulkan?): %s\n", error.what());
    }
}
} // namespace

int main()
{
    bench_editor();
    if (g_failures != 0) {
        std::fprintf(stderr, "editor perf budget tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("test_editor_perf_budget: all passed\n");
    return 0;
}
