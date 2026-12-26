// video_demo：确定性动画测试卡 用于验证离屏捕获与视频导出
//
// 交互预览：直接运行显示实时动画
// 视频导出：COSINE_EXPORT_VIDEO=out.mp4 即可走固定 fps/帧数导出
//           COSINE_EXPORT_WIDTH/HEIGHT/FPS/FRAMES/SECONDS/CODEC/CRF/BITRATE/PRESET/FALLBACK
// 单帧导出：COSINE_EXPORT_PNG=out.png 配合 COSINE_EXPORT_WIDTH/HEIGHT
// 冒烟：COSINE_EXIT_AFTER=秒

#include "video_scene.hpp"

#include "export/video_export.hpp"
#include "xel_application.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

namespace
{
glm::vec2 logical_window_viewport(const xel::Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

std::uint32_t env_u32(const char* name, std::uint32_t fallback)
{
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') return fallback;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(value, &end, 10);
    if (end == value || *end != '\0' || parsed == 0) return fallback;
    return static_cast<std::uint32_t>(parsed);
}

glm::vec2 export_viewport()
{
    return {static_cast<float>(env_u32("COSINE_EXPORT_WIDTH", 1280u)),
            static_cast<float>(env_u32("COSINE_EXPORT_HEIGHT", 720u))};
}
} // namespace

int main()
{
    try {
        xel::Application::Options options;
        options.width = 1280;
        options.height = 720;
        options.title = "video_demo - cosine video export test";
        xel::Application app{options};

        xvideo::DemoScene scene;
        scene.set_font_atlas(&app.gfx().font_atlas());

        const bool video_export = xel::exporting::video_export_requested();
        const glm::vec2 export_size = export_viewport();
        scene.set_viewport(video_export ? export_size : logical_window_viewport(app));
        app.set_overlay(&scene);

        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            if (png[0] != '\0') {
                scene.set_viewport(export_size);
                scene.set_time(0.0f, 0);
                app.set_overlay(&scene);
                const bool ok = app.save_png(png, static_cast<std::uint32_t>(export_size.x),
                                             static_cast<std::uint32_t>(export_size.y));
                std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                return ok ? 0 : 1;
            }
        }

        bool first_video_frame = true;
        return app.run([&](float dt) {
            if (video_export) {
                scene.set_viewport(export_size);
                // 导出第 0 帧显示 t=0 之后每帧按固定 dt 推进
                if (first_video_frame) {
                    first_video_frame = false;
                } else {
                    scene.advance(dt);
                }
            } else {
                scene.set_viewport(logical_window_viewport(app));
                scene.advance(dt);
            }
            app.set_overlay(&scene);
        });
    } catch (const std::exception& error) {
        std::fprintf(stderr, "video_demo fatal: %s\n", error.what());
        return 1;
    }
}
