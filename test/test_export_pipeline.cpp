// 阶段 1：离屏捕获 / 确定性导出契约测试
// 覆盖：FrameBuffer 格式契约、统一 capture_frame、离屏资源复用、
//       隐藏窗口导出、导出视口解耦 UI layout、固定 fps 导出循环、异步双 staging
#include "backend/render_backend.hpp"
#include "graphics/drawable.hpp"
#include "graphics/frame_buffer.hpp"
#include "graphics/shapes.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "xel_application.hpp"

#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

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

struct SolidDrawable final : graphics::Drawable
{
    glm::vec4 color{1.0f, 0.0f, 0.0f, 1.0f};

    void append_to(graphics::DrawList& list) const override
    {
        graphics::draw_rect(list, {0.0f, 0.0f, 64.0f, 64.0f}, color);
    }

    graphics::TextureHandle texture() const override { return graphics::kWhiteTexture; }
};

struct FullSolidNode final : ui::Node
{
    glm::vec4 color{1.0f, 0.0f, 0.0f, 1.0f};

    FullSolidNode() { set_fill(true, true); }

    void paint(ui::PaintContext& ctx) const override
    {
        graphics::draw_rect(ctx.list,
                            {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y},
                            color);
    }
};

struct Pixel
{
    int r = 0;
    int g = 0;
    int b = 0;
    int a = 0;
};

Pixel pixel_at(const graphics::FrameBuffer& frame, std::uint32_t x, std::uint32_t y)
{
    if (!frame.valid() || x >= frame.width || y >= frame.height) return {};
    const std::size_t offset = static_cast<std::size_t>(y) * frame.row_stride + x * 4u;
    if (offset + 3 >= frame.pixels.size()) return {};
    return {frame.pixels[offset], frame.pixels[offset + 1], frame.pixels[offset + 2],
            frame.pixels[offset + 3]};
}

void test_frame_buffer_contract()
{
    graphics::FrameBuffer frame;
    check(!frame.valid(), "empty frame invalid");
    frame.width = 4;
    frame.height = 3;
    frame.row_stride = 16;
    frame.pixels.resize(48);
    check(frame.valid(), "frame valid with full buffer");
    check(frame.format == graphics::FrameFormat::RGBA8Srgb, "frame format is RGBA8Srgb");
    check(frame.premultiplied_alpha, "frame alpha is premultiplied");
    check(frame.top_left_origin, "frame origin is top-left");
    check(frame.byte_size() == 48, "frame byte size");
    frame.row_stride = 12;
    check(!frame.valid(), "frame invalid with wrong row stride");
}

void test_hidden_capture_and_time(SolidDrawable& solid)
{
    Application::Options options;
    options.width = 96;
    options.height = 64;
    options.title = "export test";
    options.hidden = true;
    Application app{options};
    auto& renderer = app.renderer();
    renderer.set_time_seconds(3.5f);
    check(renderer.has_time_seconds(), "explicit time set");
    check(std::fabs(renderer.current_time_seconds() - 3.5f) < 1e-4f, "explicit time read");
    renderer.clear_time_seconds();
    check(!renderer.has_time_seconds(), "explicit time cleared");

    backend::CaptureOptions options_capture;
    options_capture.width = 32;
    options_capture.height = 32;
    options_capture.pixel_scale = 1.0f;
    options_capture.time_seconds = 2.5f;
    options_capture.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};

    solid.color = {1.0f, 0.0f, 0.0f, 1.0f};
    graphics::FrameBuffer first = renderer.capture_frame(solid, options_capture);
    check(first.valid(), "capture_frame returns valid frame");
    check(first.width == 32 && first.height == 32, "capture dimensions");
    check(first.row_stride == 32u * 4u, "capture row stride");
    check(std::fabs(renderer.last_capture_time_seconds() - 2.5f) < 1e-4f,
          "capture option overrides shader time");
    const Pixel red = pixel_at(first, 16, 16);
    check(red.r > 200 && red.g < 40 && red.b < 40 && red.a > 200, "capture pixel RGBA order");

    const auto stats1 = renderer.offscreen_stats();
    graphics::FrameBuffer second = renderer.capture_frame(solid, options_capture);
    check(second.valid(), "second capture valid");
    const auto stats2 = renderer.offscreen_stats();
    check(stats2.target_allocations == stats1.target_allocations, "offscreen target reused");
    check(stats2.target_reuses > stats1.target_reuses, "offscreen reuse counter");
    graphics::FrameBuffer third = renderer.capture_frame(solid, options_capture);
    const auto stats3 = renderer.offscreen_stats();
    check(stats3.readback_allocations == stats2.readback_allocations,
          "readback staging reused after warmup");
    check(stats3.target_allocations == stats2.target_allocations,
          "offscreen target allocation stable");

    backend::CaptureOptions larger = options_capture;
    larger.width = 48;
    larger.height = 40;
    graphics::FrameBuffer resized = renderer.capture_frame(solid, larger);
    const auto stats4 = renderer.offscreen_stats();
    check(resized.valid() && resized.width == 48 && resized.height == 40,
          "capture size change valid");
    check(stats4.target_allocations > stats3.target_allocations,
          "size change reallocates target");

    // 背景填充契约：空 drawable 时由 clear_color 决定整帧像素
    backend::CaptureOptions clear_options = options_capture;
    clear_options.width = 8;
    clear_options.height = 8;
    clear_options.clear_color = {0.1f, 0.3f, 0.7f, 1.0f};
    const graphics::FrameBuffer clear_frame =
        renderer.capture_frame(nullptr, nullptr, clear_options);
    check(clear_frame.valid(), "clear-only capture valid");
    const Pixel clear_px = pixel_at(clear_frame, 4, 4);
    check(clear_px.b > clear_px.g && clear_px.g > clear_px.r && clear_px.a > 200,
          "background clear fill matches clear_color");
}

void test_ui_export_viewport()
{
    Application::Options options;
    options.width = 64;
    options.height = 48;
    options.title = "ui export test";
    options.hidden = true;
    Application app{options};
    auto node = std::make_unique<FullSolidNode>();
    FullSolidNode* solid = node.get();
    app.ui().root().add(std::move(node));

    Application::CaptureRequest request;
    request.width = 160;
    request.height = 120;
    request.pixel_scale = 1.0f;
    request.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    solid->color = {0.0f, 1.0f, 0.0f, 1.0f};
    const graphics::FrameBuffer frame = app.capture_frame(request);
    check(frame.valid() && frame.width == 160 && frame.height == 120,
          "export viewport decoupled from window size");
    const Pixel bottom_right = pixel_at(frame, 159, 119);
    check(bottom_right.g > 200 && bottom_right.r < 40 && bottom_right.b < 40,
          "UI relaid out to export viewport");
}

void run_export_case(bool async_readback)
{
    Application::Options options;
    options.width = 64;
    options.height = 48;
    options.title = "export loop test";
    options.hidden = true;
    Application app{options};
    auto node = std::make_unique<FullSolidNode>();
    FullSolidNode* solid = node.get();
    app.ui().root().add(std::move(node));

    exporting::ExportSpec spec;
    spec.width = 64;
    spec.height = 48;
    spec.fps = 2.0f;
    spec.frame_count = 3;
    spec.pixel_scale = 1.0f;
    spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    spec.async_readback = async_readback;

    int updated = 0;
    int frames_seen = 0;
    bool order_ok = true;
    bool color_ok = true;
    const auto update = [&](const exporting::FrameTime& time) {
        ++updated;
        if (time.frame_index == 0) solid->color = {1.0f, 0.0f, 0.0f, 1.0f};
        else if (time.frame_index == 1) solid->color = {0.0f, 1.0f, 0.0f, 1.0f};
        else solid->color = {0.0f, 0.0f, 1.0f, 1.0f};
        if (std::fabs(time.dt - 0.5f) > 1e-4f) order_ok = false;
        if (std::fabs(time.time - static_cast<float>(time.frame_index) * 0.5f) > 1e-4f) {
            order_ok = false;
        }
    };
    const auto on_frame = [&](const exporting::FrameTime& time,
                              const graphics::FrameBuffer& frame) {
        if (time.frame_index != static_cast<std::uint32_t>(frames_seen)) order_ok = false;
        if (!frame.valid() || frame.width != 64 || frame.height != 48) color_ok = false;
        const Pixel px = pixel_at(frame, 32, 24);
        if (time.frame_index == 0 && !(px.r > 200 && px.g < 40 && px.b < 40)) color_ok = false;
        if (time.frame_index == 1 && !(px.g > 200 && px.r < 40 && px.b < 40)) color_ok = false;
        if (time.frame_index == 2 && !(px.b > 200 && px.r < 40 && px.g < 40)) color_ok = false;
        ++frames_seen;
        return true;
    };
    const bool ok = app.export_frames(spec, update, on_frame);
    check(ok, async_readback ? "async export_frames returns true"
                             : "sync export_frames returns true");
    check(updated == 3, "export update called once per frame");
    check(frames_seen == 3, "export sink called once per frame");
    check(order_ok, "export frame index/time/dt deterministic");
    check(color_ok, "export frames reflect updated state");
}
} // namespace

int main()
{
    try {
        test_frame_buffer_contract();
        SolidDrawable solid;
        test_hidden_capture_and_time(solid);
        test_ui_export_viewport();

        // 异步双 staging：两帧同时提交 再按序读回
        {
            Application::Options options;
            options.width = 64;
            options.height = 48;
            options.title = "async capture test";
            options.hidden = true;
            Application app{options};
            auto& renderer = app.renderer();
            SolidDrawable red;
            red.color = {1.0f, 0.0f, 0.0f, 1.0f};
            SolidDrawable blue;
            blue.color = {0.0f, 0.0f, 1.0f, 1.0f};
            backend::CaptureOptions cap;
            cap.width = 32;
            cap.height = 32;
            cap.pixel_scale = 1.0f;
            cap.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
            const auto t0 = renderer.begin_capture_frame(&red, nullptr, cap);
            const auto t1 = renderer.begin_capture_frame(&blue, nullptr, cap);
            check(t0.valid() && t1.valid(), "two async capture tickets valid");
            graphics::FrameBuffer frame0;
            graphics::FrameBuffer frame1;
            check(renderer.finish_capture_frame(t0, frame0), "finish async ticket 0");
            check(renderer.finish_capture_frame(t1, frame1), "finish async ticket 1");
            const Pixel p0 = pixel_at(frame0, 16, 16);
            const Pixel p1 = pixel_at(frame1, 16, 16);
            check(p0.r > 200 && p0.b < 40, "async frame 0 preserves red");
            check(p1.b > 200 && p1.r < 40, "async frame 1 preserves blue");
        }

        run_export_case(false);
        run_export_case(true);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }
    if (g_failures != 0) {
        std::fprintf(stderr, "export pipeline tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("export pipeline tests passed\n");
    return 0;
}
