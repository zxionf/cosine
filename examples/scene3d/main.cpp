// scene3d：3D 管线能力展示
//
// 内容：程序化生成的体素浮岛 + 三件程序化图元（球/环面/胶囊）+ 地面网格线，
// 全部走 GPU 3D 管线（深度测试 + 背面剔除），线框用 line-list 管线，
// 标签用 Camera::view_proj() 把世界坐标投影回屏幕再画 2D 文字。
//
// 按键：拖拽轨道 / 滚轮缩放 / W 线框 / G 网格 / L 太阳 / T 标签 / H HUD / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出一帧
//           COSINE_EXPORT_DELAY=秒 导出前先跑多久

#include "scene.hpp"
#include "platform/png_writer.hpp"

#include "backend/render_backend.hpp"
#include "graphics/mesh.hpp"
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
    namespace gfx = xel::graphics;

    xel::Application::Options options;
    options.width = 1180;
    options.height = 780;
    options.title = "cosine scene3d";

    xel::Application app{options};
    auto& renderer = app.renderer();

    xscene::SceneView view;
    view.set_font_atlas(&app.gfx().font_atlas());
    view.set_viewport(logical_viewport(app));

    // 地形颜色：低处草绿 → 高处雪白
    const auto heights = xscene::make_heightmap(27, 27, 6);
    const gfx::Mesh terrain = xscene::make_voxel_terrain(
        heights, 27, 27, 1.0f, xscene::srgb_linear({0.20f, 0.48f, 0.22f, 1.0f}),
        xscene::srgb_linear({0.90f, 0.93f, 0.98f, 1.0f}));

    const auto sphere_color = xscene::srgb_linear({0.36f, 0.62f, 0.98f, 1.0f});
    const auto torus_color = xscene::srgb_linear({0.94f, 0.52f, 0.32f, 1.0f});
    const auto capsule_color = xscene::srgb_linear({0.52f, 0.88f, 0.58f, 1.0f});

    const gfx::Mesh sphere = xscene::make_sphere(1.6f, 44, 26, sphere_color);
    const gfx::Mesh torus = xscene::make_torus(2.4f, 0.72f, 56, 26, torus_color);
    const gfx::Mesh capsule = xscene::make_capsule(0.85f, 2.2f, 36, 14, capsule_color);

    xscene::SceneView::Meshes meshes;
    meshes.terrain = renderer.create_mesh(terrain);
    meshes.sphere = renderer.create_mesh(sphere);
    meshes.torus = renderer.create_mesh(torus);
    meshes.capsule = renderer.create_mesh(capsule);
    meshes.grid = renderer.create_mesh(
        xscene::make_grid_lines(24.0f, 2.0f, xscene::srgb_linear({0.20f, 0.26f, 0.34f, 1.0f})));
    meshes.sphere_edges =
        renderer.create_mesh(xscene::make_edges(sphere, xscene::srgb_linear({1.0f, 1.0f, 1.0f, 1.0f})));
    meshes.torus_edges =
        renderer.create_mesh(xscene::make_edges(torus, xscene::srgb_linear({1.0f, 1.0f, 1.0f, 1.0f})));
    meshes.capsule_edges = renderer.create_mesh(
        xscene::make_edges(capsule, xscene::srgb_linear({1.0f, 1.0f, 1.0f, 1.0f})));
    view.set_meshes(meshes);
    // 冒烟与截图用：强制打开线框
    if (std::getenv("COSINE_SCENE3D_WIRE") != nullptr) view.toggle_wireframe();

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.7f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;

    app.set_overlay(&view); // 应用层 2D（HUD）交给引擎持有
    app.run([&](float dt) {
        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != view.viewport()) view.set_viewport(viewport);

        for (const auto& event : app.window().events()) {
            switch (event.type) {
                case InputEvent::Type::KeyDown:
                    switch (event.key) {
                        case KeyCode::W: view.toggle_wireframe(); break;
                        case KeyCode::G: view.toggle_grid(); break;
                        case KeyCode::L: view.toggle_sun_spin(); break;
                        case KeyCode::T: view.toggle_labels(); break;
                        case KeyCode::H: view.toggle_hud(); break;
                        case KeyCode::Escape: app.request_quit(); break;
                        default: break;
                    }
                    break;
                case InputEvent::Type::MouseButtonDown:
                    if (event.mouse_button == 0) view.begin_drag(event.mouse_pos);
                    break;
                case InputEvent::Type::MouseButtonUp:
                    if (event.mouse_button == 0) view.end_drag();
                    break;
                case InputEvent::Type::MouseMove:
                    view.drag_to(event.mouse_pos);
                    break;
                case InputEvent::Type::MouseScroll:
                    view.zoom(event.scroll_delta);
                    break;
                default:
                    break;
            }
        }

        view.set_fps(static_cast<float>(app.gfx().stats().fps));
        view.advance(dt);

        // 3D 必须在 append UI 之前：批顺序就是绘制顺序
        // 只交内容 不直接画：引擎可以在 WM_PAINT 里脱离 update 重画（实时缩放）
        app.set_scene3d(view.build_scene3d());

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const auto pixels = renderer.capture_scene3d(view.build_scene3d(), view, width, height);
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
