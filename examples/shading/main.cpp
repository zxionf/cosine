// shading：调试着色演示 —— 法线 / 深度 / uv 可视化
//
// 同一批几何体 按 1~5 切换着色模式：
//   1 lambert  正常方向光着色
//   2 unlit    顶点色（线框用的模式）
//   3 normal   世界法线当 RGB 画 → 法线翻转能一眼看出来
//   4 depth    线性视线距离走热力色带（不是原始 z 缓冲 那个在 [0,1] 上压缩得太厉害）
//   5 uv       棋盘 + 格线 → 看 uv 接缝与拉伸
//
// 按键：拖拽轨道 / Shift+拖拽平移 / 滚轮缩放 / 1~5 切模式 / W 线框
//       - = 调深度归一化范围 / G 网格 / H HUD / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_EXPORT_DELAY=秒；COSINE_SHADE_MODE=lambert|unlit|normal|depth|uv

#include "geometry.hpp"
#include "platform/png_writer.hpp"
#include "shading_scene.hpp"

#include "backend/render_backend.hpp"
#include "graphics/color.hpp"
#include "graphics/mesh.hpp"
#include "graphics/text/font_atlas.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
namespace gfx = xel::graphics;

glm::vec2 logical_viewport(const xel::Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

gfx::ShadeMode parse_mode(const char* name)
{
    const std::string text = name != nullptr ? name : "";
    if (text == "unlit") return gfx::ShadeMode::Unlit;
    if (text == "normal") return gfx::ShadeMode::Normal;
    if (text == "depth") return gfx::ShadeMode::Depth;
    if (text == "uv") return gfx::ShadeMode::Uv;
    return gfx::ShadeMode::Lambert;
}
} // namespace

int main()
{
    using xel::event::InputEvent;
    using xel::event::KeyCode;
    using xel::event::Modifier;

    xel::Application::Options options;
    options.width = 1200;
    options.height = 800;
    options.title = "cosine debug shading";

    xel::Application app{options};
    auto& renderer = app.renderer();

    xshade::ShadingScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_viewport(logical_viewport(app));

    const glm::vec4 wire_color = gfx::srgb_to_linear({0.95f, 0.97f, 1.0f, 1.0f});
    std::vector<xshade::ShadingScene::Item> items;
    const auto add_item = [&](gfx::Mesh mesh, glm::mat4 model) {
        xshade::ShadingScene::Item item;
        item.mesh = renderer.create_mesh(mesh);
        item.edges = renderer.create_mesh(xscene::make_edges(mesh, wire_color));
        item.model = model;
        items.push_back(item);
    };

    add_item(xscene::make_sphere(1.1f, 40, 24, gfx::srgb_to_linear({0.86f, 0.62f, 0.42f, 1.0f})),
             glm::translate(glm::mat4(1.0f), glm::vec3(-5.0f, 1.1f, 0.5f)));

    // 环面默认绕 Y 轴躺着 立起来才看得出法线分布
    add_item(xscene::make_torus(1.05f, 0.42f, 44, 22,
                                gfx::srgb_to_linear({0.52f, 0.72f, 0.88f, 1.0f})),
             glm::translate(glm::mat4(1.0f), glm::vec3(-2.0f, 1.15f, 0.5f)) *
                 glm::rotate(glm::mat4(1.0f), 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f)));

    add_item(xscene::make_capsule(0.45f, 1.6f, 32, 12,
                                  gfx::srgb_to_linear({0.68f, 0.82f, 0.55f, 1.0f})),
             glm::translate(glm::mat4(1.0f), glm::vec3(0.6f, 1.35f, 0.5f)));

    gfx::Mesh box = gfx::make_box({0.9f, 0.9f, 0.9f});
    const glm::vec4 box_color = gfx::srgb_to_linear({0.90f, 0.84f, 0.40f, 1.0f});
    for (auto& vertex : box.vertices) vertex.color = box_color;
    add_item(std::move(box), glm::translate(glm::mat4(1.0f), glm::vec3(3.3f, 0.9f, 0.5f)));

    add_item(xscene::make_voxel_terrain(xscene::make_heightmap(13, 13, 4), 13, 13, 0.8f,
                                        gfx::srgb_to_linear({0.30f, 0.42f, 0.52f, 1.0f}),
                                        gfx::srgb_to_linear({0.88f, 0.92f, 0.96f, 1.0f})),
             glm::translate(glm::mat4(1.0f), glm::vec3(-0.5f, 0.0f, -5.5f)));

    const std::uint32_t plane = renderer.create_mesh(gfx::make_grid_plane(200.0f));
    scene.set_meshes(plane, std::move(items));

    if (const char* mode = std::getenv("COSINE_SHADE_MODE")) scene.set_mode(parse_mode(mode));

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.5f;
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
                        case KeyCode::Digit1: scene.set_mode(gfx::ShadeMode::Lambert); break;
                        case KeyCode::Digit2: scene.set_mode(gfx::ShadeMode::Unlit); break;
                        case KeyCode::Digit3: scene.set_mode(gfx::ShadeMode::Normal); break;
                        case KeyCode::Digit4: scene.set_mode(gfx::ShadeMode::Depth); break;
                        case KeyCode::Digit5: scene.set_mode(gfx::ShadeMode::Uv); break;
                        case KeyCode::W: scene.toggle_wire(); break;
                        case KeyCode::G: scene.toggle_grid(); break;
                        case KeyCode::H: scene.toggle_hud(); break;
                        case KeyCode::Minus: scene.adjust_depth_range(1.0f / 1.2f); break;
                        case KeyCode::Equal: scene.adjust_depth_range(1.2f); break;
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
