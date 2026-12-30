// city：等距体素小城（正交投影），可切换到透视
//
// 城市是程序化生成的体素盒子：每个地块一栋楼 只生成暴露的墙面、屋顶与窗带
// 全部合并成一个网格 所以整座城只要一次 draw call。
//
// 相机默认是标准等距角（方位 45° 俯角 35.26°）+ 正交投影；
// 按 P 切透视 同一个视角立刻有近大远小。
//
// 按键：拖拽轨道 / Shift+拖拽平移 / 滚轮缩放 / P 正交↔透视 / N 换一座城
//       L 太阳自转 / G 网格 / H HUD / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出一帧
//           COSINE_EXPORT_DELAY=秒 导出前先跑多久
//           COSINE_CITY_PERSP=1 导出时用透视投影

#include "city_build.hpp"
#include "platform/png_writer.hpp"
#include "city_scene.hpp"

#include "backend/render_backend.hpp"
#include "graphics/mesh.hpp"
#include "graphics/text/font_atlas.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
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
    using xel::event::Modifier;
    namespace gfx = xel::graphics;

    xel::Application::Options options;
    options.width = 1200;
    options.height = 800;
    options.title = "cosine isometric city";

    xel::Application app{options};
    auto& renderer = app.renderer();

    xcity::CityScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_viewport(logical_viewport(app));

    xcity::CityParams params;
    xcity::CityScene::Meshes meshes;
    meshes.plane = renderer.create_mesh(gfx::make_grid_plane(600.0f));
    meshes.city = renderer.create_mesh(xcity::make_city(params));
    scene.set_meshes(meshes);

    if (std::getenv("COSINE_CITY_PERSP") != nullptr) scene.toggle_projection();

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.6f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;

    app.set_overlay(&scene); // 应用层 2D（HUD）交给引擎持有
    app.run([&](float dt) {
        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != scene.viewport()) scene.set_viewport(viewport);

        for (const auto& event : app.window().events()) {
            switch (event.type) {
                case InputEvent::Type::KeyDown:
                    switch (event.key) {
                        case KeyCode::P: scene.toggle_projection(); break;
                        case KeyCode::N:
                            // 换一座城：换种子后重建网格
                            params.seed += 977u;
                            renderer.destroy_mesh(scene.meshes().city);
                            meshes.city = renderer.create_mesh(xcity::make_city(params));
                            scene.set_meshes(meshes);
                            break;
                        case KeyCode::L: scene.toggle_sun(); break;
                        case KeyCode::G: scene.toggle_grid(); break;
                        case KeyCode::H: scene.toggle_hud(); break;
                        case KeyCode::R: scene.reset(); break;
                        case KeyCode::Escape: app.request_quit(); break;
                        default: break;
                    }
                    break;
                case InputEvent::Type::MouseButtonDown:
                    if (event.mouse_button == 0) {
                        const bool pan = (static_cast<std::uint32_t>(event.mods) &
                                          static_cast<std::uint32_t>(Modifier::Shift)) != 0;
                        scene.begin_drag(event.mouse_pos, pan);
                    }
                    break;
                case InputEvent::Type::MouseButtonUp:
                    if (event.mouse_button == 0) scene.end_drag();
                    break;
                case InputEvent::Type::MouseMove:
                    scene.drag_to(event.mouse_pos);
                    break;
                case InputEvent::Type::MouseScroll:
                    scene.zoom(event.scroll_delta);
                    break;
                default:
                    break;
            }
        }

        scene.set_fps(static_cast<float>(app.gfx().stats().fps));
        scene.advance(dt);

        // 只交内容 不直接画：引擎可以在 WM_PAINT 里脱离 update 重画（实时缩放）
        app.set_scene3d(scene.build_scene3d());

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const auto pixels = renderer.capture_scene3d(scene.build_scene3d(), scene, width, height);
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
