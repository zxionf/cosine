// grid：无限网格地面
//
// 地面不是几何体 而是 y = 0 上的一个大四边形 + 程序化着色器：
// 片元里用世界坐标算格线距离（fwidth 归一化 → 约 1 像素宽、自带抗锯齿），
// 再按到相机的距离平方衰减 融进背景。视觉上就是无限延伸的地面。
//
// 网格先画并写深度 实体面后画 靠深度测试正确遮挡。
//
// 按键：拖拽轨道 / Shift+拖拽平移 / 滚轮缩放 / [ ] 格距 / - = 渐隐 / W 线框 / G 网格 / R 重置
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出一帧
//           COSINE_EXPORT_DELAY=秒 导出前先跑多久

#include "grid_scene.hpp"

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

glm::vec4 srgb_linear(glm::vec4 color)
{
    const auto to_linear = [](float channel) {
        return channel <= 0.04045f ? channel / 12.92f
                                   : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    };
    return {to_linear(color.r), to_linear(color.g), to_linear(color.b), color.a};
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
    options.title = "cosine infinite grid";

    xel::Application app{options};
    auto& renderer = app.renderer();

    xgrid::GridScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_viewport(logical_viewport(app));

    xgrid::GridScene::Meshes meshes;
    // 四边形半边长要远超渐隐距离 否则会看到它的边
    meshes.plane = renderer.create_mesh(gfx::make_grid_plane(2000.0f));
    const gfx::Mesh cube = gfx::make_box(glm::vec3(0.5f));
    meshes.cube = renderer.create_mesh(cube);
    meshes.cube_edges = renderer.create_mesh(gfx::make_box_edges(glm::vec3(0.5f)));
    meshes.sphere = renderer.create_mesh([] {
        gfx::Mesh mesh;
        // 用后端自带的 make_box 之外的形状：一个 12 面的球太麻烦 这里用低多边形近似
        // （示例重点是网格 球只是深度参照物）
        constexpr int kSegments = 24;
        constexpr int kRings = 14;
        constexpr float kRadius = 1.6f;
        for (int ring = 0; ring <= kRings; ++ring) {
            const float v = static_cast<float>(ring) / static_cast<float>(kRings);
            const float lat = v * 3.14159265f;
            for (int segment = 0; segment <= kSegments; ++segment) {
                const float u = static_cast<float>(segment) / static_cast<float>(kSegments);
                const float lon = u * 6.28318531f;
                const glm::vec3 normal{std::sin(lat) * std::cos(lon), std::cos(lat),
                                       std::sin(lat) * std::sin(lon)};
                mesh.vertices.push_back(gfx::MeshVertex{
                    .pos = normal * kRadius, .normal = normal, .color = glm::vec4(1.0f),
                    .uv = {u, v}});
            }
        }
        const auto stride = static_cast<std::uint32_t>(kSegments + 1);
        for (int ring = 0; ring < kRings; ++ring) {
            for (int segment = 0; segment < kSegments; ++segment) {
                const std::uint32_t a = static_cast<std::uint32_t>(ring) * stride + segment;
                const std::uint32_t b = a + stride;
                mesh.indices.insert(mesh.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
            }
        }
        return mesh;
    }());
    scene.set_meshes(meshes);

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.7f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;

    bool pan_modifier = false;

    app.set_overlay(&scene); // 应用层 2D（HUD）交给引擎持有
    app.run([&](float dt) {
        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != scene.viewport()) scene.set_viewport(viewport);

        for (const auto& event : app.window().events()) {
            switch (event.type) {
                case InputEvent::Type::KeyDown:
                    switch (event.key) {
                        case KeyCode::LeftBracket: scene.adjust_cell(-1); break;
                        case KeyCode::RightBracket: scene.adjust_cell(1); break;
                        case KeyCode::Minus: scene.adjust_fade(-1); break;
                        case KeyCode::Equal: scene.adjust_fade(1); break;
                        case KeyCode::W: scene.toggle_wireframe(); break;
                        case KeyCode::G: scene.toggle_grid(); break;
                        case KeyCode::H: scene.toggle_hud(); break;
                        case KeyCode::R: scene.reset(); break;
                        case KeyCode::Escape: app.request_quit(); break;
                        default: break;
                    }
                    break;
                case InputEvent::Type::MouseButtonDown:
                    if (event.mouse_button == 0) {
                        pan_modifier =
                            (static_cast<std::uint32_t>(event.mods) &
                             static_cast<std::uint32_t>(Modifier::Shift)) != 0;
                        scene.begin_drag(event.mouse_pos, pan_modifier);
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
