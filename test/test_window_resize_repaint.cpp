// 拖动缩放时的实时重画契约
//
// 背景：Windows 拖动窗口边框缩放时 DefWindowProc 进入自己的模态循环，
// 主循环（glfwPollEvents）拿不回控制权 —— 只有窗口的 WM_PAINT 能被派发。
// 所以「画什么」必须是引擎持有的状态，不能写在 update 回调里。
//
// 锁住两件事：
//   1. update 只改状态：引擎自己按 set_scene3d / set_overlay 画，draw_calls > 0
//   2. 尺寸变化后即使不跑 run() 的循环体（模拟模态循环），
//      只要事件泵被驱动（WM_PAINT）就会重画一帧 → frame_count 递增
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/shapes.hpp"
#include "xel_application.hpp"

#include <cstdio>
#include <cstdlib>
#include <memory>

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

struct Overlay final : graphics::Drawable
{
    void append_to(graphics::DrawList& list) const override
    {
        graphics::draw_rect(list, {4.0f, 4.0f, 40.0f, 40.0f}, {0.2f, 0.9f, 0.4f, 1.0f});
    }
};

graphics::Scene3D make_scene(std::uint32_t mesh)
{
    graphics::Scene3D scene;
    scene.camera = graphics::Camera::perspective(45.0f, 1.5f, 0.1f, 100.0f);
    scene.camera.look_at({0.0f, 0.0f, 6.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    scene.draws.push_back(graphics::MeshDraw{.mesh = mesh});
    return scene;
}
} // namespace

int main()
{
    // run() 靠这个环境变量退出（与示例的冒烟开关同一口径）
#ifdef _WIN32
    _putenv_s("COSINE_EXIT_AFTER", "0.2");
#else
    setenv("COSINE_EXIT_AFTER", "0.2", 1);
#endif
    try {
        Application app{{400, 300, "resize contract"}};
        check(app.swap_chain().present_mode() == vk::PresentModeKHR::eFifo,
              "swapchain defaults to FIFO / VSync");
        const auto mesh = app.renderer().create_mesh(graphics::make_box(glm::vec3(1.0f)));
        Overlay overlay;

        // 内容交给引擎持有：update 里一个绘制调用都没有
        app.set_scene3d(make_scene(mesh));
        app.set_overlay(&overlay);

        int update_calls = 0;
        app.run([&](float) { ++update_calls; });

        check(update_calls > 0, "update callback ran");
        const auto& stats = app.gfx().stats();
        check(stats.draw.draw_calls > 0,
              "engine draws the registered content without draw calls in update");

        // 内容确实来自引擎持有的状态：清掉 3D 后 draw_calls 变少
        const std::uint32_t with_scene = stats.draw.draw_calls;
        app.window().cancel_quit();
        app.clear_scene3d();
        app.run([&](float) {});
        check(app.gfx().stats().draw.draw_calls < with_scene,
              "clear_scene3d drops the 3D draw (content is engine state)");
        check(app.gfx().stats().draw.draw_calls > 0,
              "the 2D overlay is still drawn on its own");
        app.window().cancel_quit();
        app.set_scene3d(make_scene(mesh));
        app.run([&](float) {});

        // 尺寸变化后从模态循环里重画：这里手工驱动事件泵 不走 run() 的循环体
        // （模拟 DefWindowProc 在拖动期间直接派发 WM_PAINT 的那条路径）
        app.window().cancel_quit(); // run() 退出时置了关闭位
        const std::uint64_t before = app.gfx().stats().frame_count;
        const int updates_before = update_calls;
        const float root_width_before = app.ui().root().bounds().size.x;

        app.window().set_window_size(520, 380);
        app.poll_events();

        check(app.gfx().stats().frame_count > before,
              "resize repaints without the main loop (refresh path draws a frame)");
        check(update_calls == updates_before,
              "repaint does not run the update callback (no user code inside the modal loop)");
        check(app.ui().root().bounds().size.x != root_width_before,
              "UI viewport was synced to the new window size before repainting");
        check(app.gfx().stats().draw.draw_calls > 0, "repainted frame still draws the content");

        // 脏帧渲染：关闭自动重绘后 空闲 update 不提交新帧；显式 request_redraw 才画
        app.set_auto_redraw(false);
        app.window().cancel_quit();
#ifdef _WIN32
        _putenv_s("COSINE_EXIT_AFTER", "0.1");
#else
        setenv("COSINE_EXIT_AFTER", "0.1", 1);
#endif
        const std::uint64_t idle_before = app.gfx().stats().frame_count;
        app.run([](float) {});
        check(app.gfx().stats().frame_count == idle_before,
              "idle frame with auto redraw off skips swapchain present");
        app.window().cancel_quit();
        const std::uint64_t redraw_before = app.gfx().stats().frame_count;
        app.run([&app](float) { app.request_redraw(); });
        check(app.gfx().stats().frame_count > redraw_before,
              "explicit request_redraw resumes frame submission");
    } catch (const std::exception& error) {
        std::printf("skip (no window/vulkan?): %s\n", error.what());
        return 0;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("window resize contract tests passed\n");
    return 0;
}
