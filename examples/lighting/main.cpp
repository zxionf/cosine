// lighting：光照实验室（单方向光 + 6 种光照模型对比）
//
// 左侧 3D 场景 右侧参数面板 面板只改 LightingConfig
// 快捷键：1..6 切光照模型 / W 线框 / G 网格 / H HUD / Tab 下一个预设 / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_LIGHTING_MODEL=0..5；COSINE_LIGHTING_PRESET=0..5

#include "lighting_presets.hpp"
#include "platform/png_writer.hpp"
#include "lighting_scene.hpp"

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
    options.title = "cosine lighting";

    Application app{options};
    auto& renderer = app.renderer();

    const glm::vec4 wire_color = gfx::srgb_to_linear({0.95f, 0.97f, 1.0f, 1.0f});

    gfx::Mesh sphere =
        xscene::make_sphere(0.85f, 48, 28, gfx::srgb_to_linear({0.88f, 0.58f, 0.38f, 1.0f}));
    gfx::Mesh torus =
        xscene::make_torus(0.72f, 0.30f, 44, 22, gfx::srgb_to_linear({0.42f, 0.68f, 0.92f, 1.0f}));
    gfx::Mesh capsule =
        xscene::make_capsule(0.38f, 1.4f, 32, 12, gfx::srgb_to_linear({0.58f, 0.82f, 0.50f, 1.0f}));
    gfx::Mesh box = gfx::make_box({0.68f, 0.68f, 0.68f});
    const glm::vec4 box_color = gfx::srgb_to_linear({0.92f, 0.82f, 0.36f, 1.0f});
    for (auto& vertex : box.vertices) vertex.color = box_color;
    gfx::Mesh low_poly = xscene::make_sphere(0.68f, 12, 8, gfx::srgb_to_linear({0.78f, 0.50f, 0.76f, 1.0f}));
    const gfx::Mesh grid = gfx::make_grid_plane(200.0f);

    const std::uint32_t sphere_mesh = renderer.create_mesh(sphere);
    const std::uint32_t torus_mesh = renderer.create_mesh(torus);
    const std::uint32_t capsule_mesh = renderer.create_mesh(capsule);
    const std::uint32_t box_mesh = renderer.create_mesh(box);
    const std::uint32_t low_poly_mesh = renderer.create_mesh(low_poly);
    const std::uint32_t grid_mesh = renderer.create_mesh(grid);

    const std::uint32_t sphere_edges = renderer.create_mesh(xscene::make_edges(sphere, wire_color));
    const std::uint32_t torus_edges = renderer.create_mesh(xscene::make_edges(torus, wire_color));
    const std::uint32_t capsule_edges =
        renderer.create_mesh(xscene::make_edges(capsule, wire_color));
    const std::uint32_t box_edges = renderer.create_mesh(xscene::make_edges(box, wire_color));
    const std::uint32_t low_poly_edges =
        renderer.create_mesh(xscene::make_edges(low_poly, wire_color));

    xlight::LightingScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());

    const auto at = [](float x, float y, float z) {
        return glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
    };
    const glm::mat4 torus_rot =
        glm::rotate(glm::mat4(1.0f), 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));

    std::vector<xlight::LightingScene::Item> items;
    items.push_back({sphere_mesh, sphere_edges, at(-3.3f, 0.95f, 0.25f)});
    items.push_back({torus_mesh, torus_edges, at(-1.5f, 1.1f, 0.25f) * torus_rot});
    items.push_back({capsule_mesh, capsule_edges, at(0.35f, 0.95f, 0.25f)});
    items.push_back({box_mesh, box_edges, at(2.05f, 0.75f, 0.25f)});
    items.push_back({low_poly_mesh, low_poly_edges, at(3.85f, 0.75f, 0.25f)});
    scene.set_assets(grid_mesh, std::move(items));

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
    int preset_index = 0;

    panel->add(std::make_unique<ui::Label>("光照实验室", 18.0f));

    ui::Dropdown* preset_dd = nullptr;
    ui::Dropdown* model_dd = nullptr;
    ui::Slider* azimuth_slider = nullptr;
    ui::Slider* elevation_slider = nullptr;
    ui::Slider* ambient_slider = nullptr;
    ui::Slider* intensity_slider = nullptr;
    ui::Slider* specular_slider = nullptr;
    ui::Slider* shininess_slider = nullptr;
    ui::Checkbox* grid_check = nullptr;
    ui::Checkbox* wire_check = nullptr;
    ui::Checkbox* hud_check = nullptr;

    {
        std::vector<std::string> names;
        for (int i = 0; i < xlight::kPresetCount; ++i) names.emplace_back(xlight::preset_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        preset_dd = widget.get();
        widget->set_on_change([&](int index) {
            preset_index = index;
            xlight::apply_preset(index, scene.config());
            if (sync_widgets) sync_widgets();
        });
        make_row("预设", std::move(widget));
    }

    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"1 Lambert 漫反射", "2 Half-Lambert 柔光",
                                     "3 Phong 经典高光", "4 Blinn-Phong 高光",
                                     "5 Toon 卡通", "6 Flat 硬边"},
            0);
        model_dd = widget.get();
        widget->set_on_change(
            [&](int index) { scene.config().model = static_cast<xlight::LightModel>(index); });
        make_row("光照模型", std::move(widget));
    }

    auto add_float_row = [&](const char* label, float xlight::LightingConfig::* field, float lo,
                             float hi, float step, const char* format, ui::Slider** out) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        if (out != nullptr) *out = widget.get();
        widget->set_range(lo, hi);
        widget->set_step(step);
        widget->set_format(format);
        widget->set_value(scene.config().*field);
        widget->set_on_change(
            [&scene, field](float value) { scene.config().*field = value; });
        make_row(label, std::move(widget));
    };

    add_float_row("光源方位", &xlight::LightingConfig::azimuth, -180.0f, 180.0f, 1.0f,
                  "{:.0f}", &azimuth_slider);
    add_float_row("光源高度", &xlight::LightingConfig::elevation, -10.0f, 89.0f, 1.0f,
                  "{:.0f}", &elevation_slider);
    add_float_row("环境光", &xlight::LightingConfig::ambient, 0.0f, 1.0f, 0.0f, "{:.2f}",
                  &ambient_slider);
    add_float_row("漫反射强度", &xlight::LightingConfig::intensity, 0.0f, 2.0f, 0.0f,
                  "{:.2f}", &intensity_slider);
    add_float_row("高光强度", &xlight::LightingConfig::specular, 0.0f, 2.0f, 0.0f, "{:.2f}",
                  &specular_slider);
    add_float_row("高光指数", &xlight::LightingConfig::shininess, 1.0f, 128.0f, 1.0f,
                  "{:.0f}", &shininess_slider);

    auto add_check = [&](const char* label, bool xlight::LightingConfig::* field,
                         ui::Checkbox** out) {
        auto widget = std::make_unique<ui::Checkbox>(label, scene.config().*field);
        if (out != nullptr) *out = widget.get();
        widget->set_on_change(
            [&scene, field](bool on) { scene.config().*field = on; });
        panel->add(std::move(widget));
    };
    add_check("网格", &xlight::LightingConfig::grid, &grid_check);
    add_check("线框", &xlight::LightingConfig::wire, &wire_check);
    add_check("HUD", &xlight::LightingConfig::hud, &hud_check);

    panel->add(std::make_unique<ui::Button>("重置", [&] {
        scene.config() = xlight::LightingConfig{};
        preset_index = 0;
        scene.reset();
        if (preset_dd != nullptr) preset_dd->set_selected(0, false);
        if (sync_widgets) sync_widgets();
    }));

    auto stats_owned = std::make_unique<ui::Label>("", 13.0f);
    ui::Label* stats_label = stats_owned.get();
    panel->add(std::move(stats_owned));

    sync_widgets = [&] {
        preset_dd->set_selected(preset_index, false);
        model_dd->set_selected(static_cast<int>(scene.config().model), false);
        azimuth_slider->set_value(scene.config().azimuth);
        elevation_slider->set_value(scene.config().elevation);
        ambient_slider->set_value(scene.config().ambient);
        intensity_slider->set_value(scene.config().intensity);
        specular_slider->set_value(scene.config().specular);
        shininess_slider->set_value(scene.config().shininess);
        grid_check->set_checked(scene.config().grid);
        wire_check->set_checked(scene.config().wire);
        hud_check->set_checked(scene.config().hud);
    };

    if (const char* model_env = std::getenv("COSINE_LIGHTING_MODEL")) {
        const int index = std::clamp(std::atoi(model_env), 0, xlight::kModelCount - 1);
        scene.config().model = static_cast<xlight::LightModel>(index);
    }
    if (const char* preset_env = std::getenv("COSINE_LIGHTING_PRESET")) {
        preset_index = std::clamp(std::atoi(preset_env), 0, xlight::kPresetCount - 1);
        xlight::apply_preset(preset_index, scene.config());
    }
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

    const auto set_model = [&](xlight::LightModel model) {
        scene.config().model = model;
        model_dd->set_selected(static_cast<int>(model), false);
    };
    const auto next_preset = [&] {
        preset_index = (preset_index + 1) % xlight::kPresetCount;
        xlight::apply_preset(preset_index, scene.config());
        sync_widgets();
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
                        case KeyCode::Digit1: set_model(xlight::LightModel::Lambert); break;
                        case KeyCode::Digit2: set_model(xlight::LightModel::HalfLambert); break;
                        case KeyCode::Digit3: set_model(xlight::LightModel::Phong); break;
                        case KeyCode::Digit4: set_model(xlight::LightModel::BlinnPhong); break;
                        case KeyCode::Digit5: set_model(xlight::LightModel::Toon); break;
                        case KeyCode::Digit6: set_model(xlight::LightModel::Flat); break;
                        case KeyCode::W:
                            scene.config().wire = !scene.config().wire;
                            wire_check->set_checked(scene.config().wire);
                            break;
                        case KeyCode::G:
                            scene.config().grid = !scene.config().grid;
                            grid_check->set_checked(scene.config().grid);
                            break;
                        case KeyCode::H:
                            scene.config().hud = !scene.config().hud;
                            hud_check->set_checked(scene.config().hud);
                            break;
                        case KeyCode::Tab:
                            next_preset();
                            break;
                        case KeyCode::R:
                            scene.config() = xlight::LightingConfig{};
                            preset_index = 0;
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

        scene.set_fps(static_cast<float>(app.gfx().stats().fps));
        app.set_scene3d(scene.build_scene3d());

        stats_timer += dt;
        if (stats_timer >= 0.25f) {
            stats_timer = 0.0f;
            char buffer[160];
            std::snprintf(buffer, sizeof(buffer), "%.0f fps   %s   az %.0f/el %.0f   spec %.2f",
                          static_cast<double>(app.gfx().stats().fps),
                          xlight::model_name(scene.config().model),
                          static_cast<double>(scene.config().azimuth),
                          static_cast<double>(scene.config().elevation),
                          static_cast<double>(scene.config().specular));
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

    return 0;
}
