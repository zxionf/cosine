// 多窗口契约（P2-4）。
//
// 锁住两件事：
//   1. **每窗口独立**：UIRoot / Renderer / SwapChain / FrameLoop 各窗口不同实例
//   2. **设备级共享**：字体图集（16MB 纹理 + 字形缓存）与管线缓存必须是同一个对象
//
// 这两条一旦破掉，多窗口要么串台（UI 树共享），要么爆显存（字体每窗口一份）。

#include "xel_application.hpp"

#include "platform/window.hpp"

#include <cassert>
#include <cstdio>
#include <memory>

namespace
{
// GLFW 是进程级会话：窗口之间共享 init/terminate。
// 这条一旦破掉，销毁第一个窗口会连带让其他窗口失效（重启应用才能恢复）。
void test_glfw_session_is_shared()
{
    using xel::backend::Window;
    auto a = std::make_unique<Window>(64, 64, "session-a");
    auto b = std::make_unique<Window>(64, 64, "session-b");

    a.reset();  // 销毁第一个窗口

    // 第二个窗口必须仍然可用（不能因为 a 的析构而被 terminate）。
    const auto extent = b->get_extent();
    assert(extent.width > 0 || b->framebuffer_scale().first > 0.0f);
    const auto scale = b->framebuffer_scale();
    assert(scale.first > 0.0f);
    assert(!b->quit_requested());
}
} // namespace

int main()
{
    test_glfw_session_is_shared();

    xel::Application app{{320, 240, "multi-window A"}};

    // 单窗口时句柄是 0，接口默认值指向它。
    assert(app.window_count() == 1);
    assert(xel::kMainWindow == 0);

    const auto second = app.create_window({320, 240, "multi-window B"});
    assert(app.window_count() == 2);
    assert(second != xel::kMainWindow);

    // ── 每窗口独立 ────────────────────────────────────────────────
    assert(&app.ui() != &app.ui(second));
    assert(&app.ui().root() != &app.ui(second).root());
    assert(&app.renderer() != &app.renderer(second));
    assert(&app.swap_chain() != &app.swap_chain(second));
    assert(&app.frame_loop() != &app.frame_loop(second));
    assert(&app.window() != &app.window(second));

    // 各自的比例是独立事实（改一个不影响另一个）。
    app.set_ui_scale(second, 1.5f);
    assert(app.ui_scale(second) == 1.5f);
    assert(app.ui_scale(xel::kMainWindow) != 1.5f);

    // ── 设备级共享 ────────────────────────────────────────────────
    // 字体图集必须同一份：两个 renderer 的 font_atlas() 指向同一地址。
    assert(&app.gfx().font_atlas() == &app.gfx(second).font_atlas());
    // 管线缓存也是设备级的：描述符布局 / 管线布局 / pipeline 每个 device 一份。
    assert(&app.renderer().pipeline_cache() == &app.renderer(second).pipeline_cache());
    // 两个窗口注册的是同一份规格（同 key 返回同一个 id），不会重复建 pipeline。
    assert(app.renderer().ui_pipeline_id() == app.renderer(second).ui_pipeline_id());

    // 缓存不认识具体着色器：任意规格都能注册（只建布局，不碰着色器）。
    auto& cache = app.renderer().pipeline_cache();
    const xel::backend::vulkan::PipelineDesc probe_desc{
        .bindings = {{.binding = 0,
                      .type = vk::DescriptorType::eUniformBuffer,
                      .stages = vk::ShaderStageFlagBits::eVertex}},
        .push_stages = vk::ShaderStageFlagBits::eVertex,
        .push_size = 16};
    const auto probe = cache.add("probe", probe_desc);
    assert(probe != xel::backend::vulkan::PipelineCache::kInvalid);
    assert(probe != app.renderer().ui_pipeline_id());
    assert(cache.id("probe") == probe);
    assert(cache.add("probe", probe_desc) == probe);  // 同 key 幂等

    // ── 关闭一个窗口不影响另一个 ──────────────────────────────────
    app.close_window(second);
    assert(app.window_count() == 2);          // 回收发生在 run() 末尾
    assert(!app.quit_requested());            // 主窗口还开着
    assert(app.ui().root().bounds().size.x >= 0.0f);  // 主窗口 UI 仍可用

    // 关掉主窗口后所有窗口都关了 → 主循环应退出。
    app.close_window(xel::kMainWindow);
    assert(app.quit_requested());

    std::printf("multi-window: all checks passed (2 windows, shared pipeline + font atlas)\n");
    return 0;
}
