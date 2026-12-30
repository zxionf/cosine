// normals：法线实验室（法线着色 / 法线向量 / 非均匀缩放 / 法线贴图）
//
// 左侧 3D 场景 右侧参数面板 面板只改 NormalsConfig
// 快捷键：1..4 切演示 / W 线框 / M 法线贴图 / X 错误法线矩阵 / H HUD / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_NORMALS_MODE=0..3；COSINE_NORMALS_NAIVE=1；COSINE_NORMALS_NO_MAP=1

#include "normal_geometry.hpp"
#include "platform/png_writer.hpp"
#include "normal_map.hpp"
#include "normals_scene.hpp"

#include "backend/render_backend.hpp"
#include "geometry.hpp"
#include "graphics/color.hpp"
#include "graphics/mesh.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "xel_application.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace xel;
namespace gfx = xel::graphics;

constexpr float kPanelWidth = 330.0f;
constexpr float kLabelWidth = 96.0f;

glm::vec2 logical_viewport(const Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

// 离屏导出时把 3D HUD 和 UI 面板叠在一起（实时渲染时 HUD 走 overlay、面板走 root）
struct StackedDrawable final : gfx::Drawable
{
    StackedDrawable(const gfx::Drawable* a, const gfx::Drawable* b) : first(a), second(b) {}

    const gfx::Drawable* first = nullptr;
    const gfx::Drawable* second = nullptr;

    void append_to(gfx::DrawList& list) const override
    {
        if (first != nullptr) first->append_to(list);
        if (second != nullptr) second->append_to(list);
    }
    gfx::TextureHandle texture() const override { return gfx::kWhiteTexture; }
};
} // namespace

int main()
{
    Application::Options options;
    options.width = 1180;
    options.height = 760;
    options.title = "cosine normals";

    Application app{options};
    auto& renderer = app.renderer();

    const glm::vec4 wire_color = gfx::srgb_to_linear({0.95f, 0.97f, 1.0f, 1.0f});
    const glm::vec4 normal_line_color = gfx::srgb_to_linear({0.25f, 0.85f, 1.0f, 1.0f});

    gfx::Mesh sphere =
        xscene::make_sphere(0.85f, 40, 24, gfx::srgb_to_linear({0.86f, 0.62f, 0.42f, 1.0f}));
    gfx::Mesh sphere_flat = xnormal::make_flat_normals(sphere);
    gfx::Mesh torus =
        xscene::make_torus(0.72f, 0.30f, 44, 22, gfx::srgb_to_linear({0.52f, 0.72f, 0.88f, 1.0f}));
    gfx::Mesh capsule =
        xscene::make_capsule(0.38f, 1.4f, 32, 12, gfx::srgb_to_linear({0.68f, 0.82f, 0.55f, 1.0f}));
    gfx::Mesh box = gfx::make_box({0.72f, 0.72f, 0.72f});
    const glm::vec4 box_color = gfx::srgb_to_linear({0.90f, 0.84f, 0.40f, 1.0f});
    for (auto& vertex : box.vertices) vertex.color = box_color;

    gfx::Mesh panel_cpu = xnormal::make_uv_panel({2.6f, 1.7f}, {2.0f, 2.0f});
    const glm::vec4 panel_color = gfx::srgb_to_linear({0.72f, 0.76f, 0.82f, 1.0f});
    for (auto& vertex : panel_cpu.vertices) vertex.color = panel_color;
    const gfx::Mesh grid = gfx::make_grid_plane(200.0f);

    const std::uint32_t sphere_mesh = renderer.create_mesh(sphere);
    const std::uint32_t sphere_flat_mesh = renderer.create_mesh(sphere_flat);
    const std::uint32_t torus_mesh = renderer.create_mesh(torus);
    const std::uint32_t capsule_mesh = renderer.create_mesh(capsule);
    const std::uint32_t box_mesh = renderer.create_mesh(box);
    const std::uint32_t panel_mesh = renderer.create_mesh(panel_cpu);
    const std::uint32_t grid_mesh = renderer.create_mesh(grid);

    const std::uint32_t sphere_edges = renderer.create_mesh(xscene::make_edges(sphere, wire_color));
    const std::uint32_t sphere_flat_edges =
        renderer.create_mesh(xscene::make_edges(sphere_flat, wire_color));
    const std::uint32_t torus_edges = renderer.create_mesh(xscene::make_edges(torus, wire_color));
    const std::uint32_t capsule_edges =
        renderer.create_mesh(xscene::make_edges(capsule, wire_color));
    const std::uint32_t box_edges = renderer.create_mesh(xscene::make_edges(box, wire_color));

    const std::vector<unsigned char> normal_pixels = xnormal::make_normal_map_pixels(128, 0.08f);
    const gfx::TextureHandle normal_map = renderer.create_texture(
        128, 128, normal_pixels.data(), gfx::TextureFormat::Unorm, gfx::TextureWrap::Repeat);

    xnormal::NormalsScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());

    using xnormal::DemoMode;
    constexpr std::uint32_t m_color = 1u << 0;
    constexpr std::uint32_t m_vectors = 1u << 1;
    constexpr std::uint32_t m_scale = 1u << 2;
    constexpr std::uint32_t m_map = 1u << 3;

    std::vector<xnormal::NormalsScene::Item> items;
    const auto add_item = [&](std::uint32_t mesh, std::uint32_t edges, glm::mat4 model,
                              std::uint32_t modes, bool map_subject) {
        xnormal::NormalsScene::Item item;
        item.mesh = mesh;
        item.edges = edges;
        item.model = model;
        item.modes = modes;
        item.map_subject = map_subject;
        items.push_back(item);
        return items.size() - 1;
    };

    const auto at = [](float x, float y, float z) {
        return glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
    };
    const glm::mat4 torus_rot =
        glm::rotate(glm::mat4(1.0f), 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));

    // 基础展示（法线着色 / 法线向量）：平滑球 / 硬边球 / 环 / 胶囊 / 立方体
    const std::size_t smooth_item =
        add_item(sphere_mesh, sphere_edges, at(-3.9f, 0.9f, 0.25f), m_color | m_vectors, false);
    const std::size_t flat_item =
        add_item(sphere_flat_mesh, sphere_flat_edges, at(-2.05f, 0.9f, 0.25f),
                 m_color | m_vectors, false);
    const std::size_t torus_item =
        add_item(torus_mesh, torus_edges, at(0.0f, 1.1f, 0.25f) * torus_rot,
                 m_color | m_vectors, false);
    const std::size_t capsule_item =
        add_item(capsule_mesh, capsule_edges, at(2.0f, 0.95f, 0.25f), m_color | m_vectors, false);
    const std::size_t box_item =
        add_item(box_mesh, box_edges, at(3.5f, 0.75f, 0.25f), m_color | m_vectors, false);

    // 非均匀缩放对比：参考球 / X 向拉伸 2x 的球 / X 向拉伸 2x 的立方体
    const glm::mat4 stretch2 = glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 1.0f, 1.0f));
    add_item(sphere_mesh, sphere_edges, at(-3.6f, 0.95f, 0.3f), m_scale, false);
    add_item(sphere_mesh, sphere_edges, at(-0.9f, 0.95f, 0.3f) * stretch2, m_scale, false);
    add_item(box_mesh, box_edges, at(2.9f, 0.85f, 0.3f) * stretch2, m_scale, false);

    // 法线贴图模式：背景板 + 参考球（无贴图）+ 贴图球 / 环 / 立方体
    add_item(panel_mesh, gfx::kInvalidMesh, at(0.3f, 1.9f, -1.6f), m_map, true);
    add_item(sphere_mesh, sphere_edges, at(-3.8f, 0.9f, 0.45f), m_map, false);
    add_item(sphere_mesh, sphere_edges, at(-1.5f, 0.9f, 0.45f), m_map, true);
    add_item(torus_mesh, torus_edges, at(1.0f, 1.1f, 0.45f) * torus_rot, m_map, true);
    add_item(box_mesh, box_edges, at(3.4f, 0.75f, 0.45f), m_map, true);

    struct LineSource
    {
        std::size_t item = 0;
        const gfx::Mesh* cpu = nullptr;
        std::uint32_t mesh = gfx::kInvalidMesh;
    };
    std::vector<LineSource> line_sources = {
        {smooth_item, &sphere, gfx::kInvalidMesh},
        {flat_item, &sphere_flat, gfx::kInvalidMesh},
        {torus_item, &torus, gfx::kInvalidMesh},
        {capsule_item, &capsule, gfx::kInvalidMesh},
        {box_item, &box, gfx::kInvalidMesh},
    };

    float built_line_length = -1.0f;
    const auto rebuild_lines = [&](float length) {
        built_line_length = length;
        for (LineSource& source : line_sources) {
            if (source.mesh != gfx::kInvalidMesh) renderer.destroy_mesh(source.mesh);
            const gfx::Mesh lines =
                xnormal::make_normal_lines(*source.cpu, length, normal_line_color);
            source.mesh = renderer.create_mesh(lines);
            scene.items()[source.item].normals = source.mesh;
        }
    };
    scene.set_assets(grid_mesh, normal_map, std::move(items));
    rebuild_lines(scene.config().line_length);

    // 右侧参数面板：Splitter 第一格是透明 Spacer（3D 场景在后面铺满）
    auto spacer = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    spacer->set_flex_grow(1.0f);
    auto panel_owned = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Panel* panel = panel_owned.get();
    panel->set_padding(12.0f);
    panel->set_spacing(6.0f);
    panel->set_cross_align(ui::Align::h_stretch());

    auto splitter = std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    splitter->set_fixed_second(kPanelWidth);
    splitter->set_panes(std::move(spacer), std::move(panel_owned));
    splitter->set_fill(true, true);
    app.ui().root().add(std::move(splitter));

    auto make_row = [&](const char* label, std::unique_ptr<ui::Node> control) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
            row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto text = std::make_unique<ui::Label>(label, 14.0f);
        text->set_min_size({kLabelWidth, 0.0f});
        row->add(std::move(text));
        control->set_fill(true, false);
        row->add(std::move(control));
        panel->add(std::move(row));
    };

    std::function<void()> sync_widgets;

    panel->add(std::make_unique<ui::Label>("法线实验室", 18.0f));

    ui::Dropdown* mode_dd = nullptr;
    ui::Slider* line_slider = nullptr;
    ui::Slider* strength_slider = nullptr;
    ui::Checkbox* map_check = nullptr;
    ui::Checkbox* wire_check = nullptr;
    ui::Checkbox* grid_check = nullptr;
    ui::Checkbox* naive_check = nullptr;
    ui::Checkbox* hud_check = nullptr;

    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"1 法线着色", "2 法线向量", "3 非均匀缩放", "4 法线贴图"}, 0);
        mode_dd = widget.get();
        widget->set_on_change(
            [&](int index) { scene.config().mode = static_cast<DemoMode>(index); });
        make_row("演示模式", std::move(widget));
    }

    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        line_slider = widget.get();
        widget->set_range(0.1f, 1.5f);
        widget->set_format("{:.2f}");
        widget->set_value(scene.config().line_length);
        widget->set_on_change([&](float value) { scene.config().line_length = value; });
        make_row("法线长度", std::move(widget));
    }

    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        strength_slider = widget.get();
        widget->set_range(0.0f, 2.0f);
        widget->set_format("{:.2f}");
        widget->set_value(scene.config().normal_map_strength);
        widget->set_on_change([&](float value) { scene.config().normal_map_strength = value; });
        make_row("贴图强度", std::move(widget));
    }

    auto add_check = [&](const char* label, bool value, ui::Checkbox** out,
                         std::function<void(bool)> on_change) {
        auto widget = std::make_unique<ui::Checkbox>(label, value);
        if (out != nullptr) *out = widget.get();
        widget->set_on_change(std::move(on_change));
        panel->add(std::move(widget));
    };
    add_check("法线贴图", scene.config().normal_map_on, &map_check,
              [&](bool on) { scene.config().normal_map_on = on; });
    add_check("线框", scene.config().wire, &wire_check,
              [&](bool on) { scene.config().wire = on; });
    add_check("网格", scene.config().grid, &grid_check,
              [&](bool on) { scene.config().grid = on; });
    add_check("错误法线矩阵 (对比)", scene.config().naive_matrix, &naive_check,
              [&](bool on) { scene.config().naive_matrix = on; });
    add_check("HUD", scene.config().hud, &hud_check,
              [&](bool on) { scene.config().hud = on; });

    sync_widgets = [&] {
        mode_dd->set_selected(static_cast<int>(scene.config().mode), false);
        line_slider->set_value(scene.config().line_length);
        strength_slider->set_value(scene.config().normal_map_strength);
        map_check->set_checked(scene.config().normal_map_on);
        wire_check->set_checked(scene.config().wire);
        grid_check->set_checked(scene.config().grid);
        naive_check->set_checked(scene.config().naive_matrix);
        hud_check->set_checked(scene.config().hud);
    };

    panel->add(std::make_unique<ui::Button>("重置", [&] {
        scene.config() = xnormal::NormalsConfig{};
        scene.reset();
        sync_widgets();
    }));

    auto stats_owned = std::make_unique<ui::Label>("", 13.0f);
    ui::Label* stats_label = stats_owned.get();
    panel->add(std::move(stats_owned));

    if (const char* mode_env = std::getenv("COSINE_NORMALS_MODE")) {
        const int index = std::clamp(std::atoi(mode_env), 0, xnormal::kModeCount - 1);
        scene.config().mode = static_cast<DemoMode>(index);
    }
    if (std::getenv("COSINE_NORMALS_NAIVE") != nullptr) scene.config().naive_matrix = true;
    if (std::getenv("COSINE_NORMALS_NO_MAP") != nullptr) scene.config().normal_map_on = false;
    sync_widgets();

    StackedDrawable export_overlay{&scene, &app.ui().root()};

    app.set_overlay(&scene);

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.5f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;
    float stats_timer = 0.0f;

    const auto set_mode = [&](DemoMode mode) {
        scene.config().mode = mode;
        mode_dd->set_selected(static_cast<int>(mode), false);
    };

    app.run([&](float dt) {
        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != scene.viewport() || scene.panel_width() != kPanelWidth) {
            scene.set_viewport(viewport, kPanelWidth);
        }

        using xel::event::InputEvent;
        using xel::event::KeyCode;
        using xel::event::Modifier;
        for (const auto& event : app.window().events()) {
            const bool in_panel = event.mouse_pos.x >= viewport.x - kPanelWidth;
            switch (event.type) {
                case InputEvent::Type::KeyDown:
                    switch (event.key) {
                        case KeyCode::Digit1: set_mode(DemoMode::NormalColor); break;
                        case KeyCode::Digit2: set_mode(DemoMode::NormalVectors); break;
                        case KeyCode::Digit3: set_mode(DemoMode::NonUniformScale); break;
                        case KeyCode::Digit4: set_mode(DemoMode::NormalMap); break;
                        case KeyCode::W:
                            scene.config().wire = !scene.config().wire;
                            wire_check->set_checked(scene.config().wire);
                            break;
                        case KeyCode::M:
                            scene.config().normal_map_on = !scene.config().normal_map_on;
                            map_check->set_checked(scene.config().normal_map_on);
                            break;
                        case KeyCode::X:
                            scene.config().naive_matrix = !scene.config().naive_matrix;
                            naive_check->set_checked(scene.config().naive_matrix);
                            break;
                        case KeyCode::H:
                            scene.config().hud = !scene.config().hud;
                            hud_check->set_checked(scene.config().hud);
                            break;
                        case KeyCode::R:
                            scene.config() = xnormal::NormalsConfig{};
                            scene.reset();
                            sync_widgets();
                            break;
                        case KeyCode::Escape:
                            app.request_quit();
                            break;
                        default:
                            break;
                    }
                    break;
                case InputEvent::Type::MouseButtonDown:
                    if (event.mouse_button == 0 && !in_panel) {
                        const bool pan =
                            (static_cast<std::uint32_t>(event.mods)
                             & static_cast<std::uint32_t>(Modifier::Shift)) != 0;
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
                    if (!in_panel) scene.zoom(event.scroll_delta);
                    break;
                default:
                    break;
            }
        }

        if (scene.config().line_length != built_line_length) {
            rebuild_lines(scene.config().line_length);
        }

        scene.set_fps(static_cast<float>(app.gfx().stats().fps));
        app.set_scene3d(scene.build_scene3d());

        stats_timer += dt;
        if (stats_timer >= 0.25f) {
            stats_timer = 0.0f;
            char buffer[128];
            std::snprintf(buffer, sizeof(buffer), "%.0f fps   mode %d   line %.2f   map %.2f",
                          static_cast<double>(app.gfx().stats().fps),
                          static_cast<int>(scene.config().mode),
                          static_cast<double>(scene.config().line_length),
                          static_cast<double>(scene.config().normal_map_strength));
            stats_label->set_text(buffer);
        }

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const auto pixels =
                renderer.capture_scene3d(scene.build_scene3d(), export_overlay, width, height);
            if (xel::backend::write_png(export_path, width, height, pixels)) {
                std::printf("exported %s (%ux%u)\n", export_path.c_str(), width, height);
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    if (normal_map != gfx::kNoTexture) renderer.destroy_texture(normal_map);
    return 0;
}
