// cube：三维旋转立方体（三轴自转 + 透视投影）
//
// 后端只有一条 2D 批管线（顶点 vec2 / 无深度附件），所以 3D 变换在 CPU 侧完成：
// 三轴旋转 → 透视投影 → 背面剔除 → 按深度排序 → 交给现有 2D 图元绘制。
// 立方体是凸体，剔除 + 排序是精确解，与深度测试结果一致。
//
// 按键：Space 暂停 / R 重置 / W 线框 / H HUD / 左键拖动旋转 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 用于冒烟；COSINE_EXPORT_PNG=路径 离屏导出一帧
//           COSINE_EXPORT_DELAY=秒 导出前先跑多久（默认 0.8s 这样导出的图能看出旋转）

#include "cube.hpp"

#include "backend/render_backend.hpp"
#include "graphics/text/font_atlas.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
glm::vec2 logical_viewport(const xel::Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}
} // namespace

int main()
{
    using xel::event::InputEvent;
    using xel::event::KeyCode;

    xel::Application::Options options;
    options.width = 1100;
    options.height = 760;
    options.title = "cosine cube";

    xel::Application app{options};

    xcube::CubeScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_viewport(logical_viewport(app));

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.8f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;

    app.run([&](float dt) {
        // 视口跟随窗口尺寸：DPI 或 resize 后投影的 aspect 才对
        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != scene.viewport()) scene.set_viewport(viewport);

        for (const auto& event : app.window().events()) {
            switch (event.type) {
                case InputEvent::Type::KeyDown:
                    switch (event.key) {
                        case KeyCode::Space: scene.toggle_paused(); break;
                        case KeyCode::R: scene.reset(); break;
                        case KeyCode::W: scene.toggle_wireframe(); break;
                        case KeyCode::H: scene.toggle_hud(); break;
                        case KeyCode::Escape: app.request_quit(); break;
                        default: break;
                    }
                    break;
                case InputEvent::Type::MouseButtonDown:
                    if (event.mouse_button == 0) scene.begin_drag(event.mouse_pos);
                    break;
                case InputEvent::Type::MouseButtonUp:
                    if (event.mouse_button == 0) scene.end_drag();
                    break;
                case InputEvent::Type::MouseMove:
                    scene.drag_to(event.mouse_pos);
                    break;
                default:
                    break;
            }
        }

        scene.set_fps(static_cast<float>(app.gfx().stats().fps));
        scene.advance(dt);
        app.renderer().draw(scene);

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const auto pixels = app.gfx().capture(scene, width, height);
            if (xel::backend::write_png(export_path, width, height, pixels)) {
                std::printf("exported %s (%ux%u)\n", export_path.c_str(), width, height);
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    return 0;
}
