// raytrace：光线追踪实验室（GPU 片元着色器解析光追）
//
// 类型说明：
//   实现形态：片元着色器解析光追（屏幕 quad + fragment shader 解析球面/平面求交 不走 Vulkan RT 加速结构）
//   算法模型：简化版蒙特卡洛路径追踪（混合 Whitted 镜面/玻璃递归）
//   漫反射：cosine hemisphere 随机弹射 + 面光源 NEE + 软阴影圆盘采样 + 多采样抖动 + 时间累积
//   非完整 Path Tracing：弹射深度固定较小 无俄罗斯轮盘/MIS/复杂 BRDF
//
// 左侧光线追踪画面 右侧参数面板 面板只改 RaytraceConfig
// 快捷键：1..3 切场景 / D 切显示模式 / Tab 下一个预设 / H HUD / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_RAYTRACE_SCENE=0..2；COSINE_RAYTRACE_DISPLAY=0..4；COSINE_RAYTRACE_PRESET=0..3

#include "raytrace_presets.hpp"
#include "platform/png_writer.hpp"
#include "raytrace_scene.hpp"

#include "backend/render_backend.hpp"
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

#include <algorithm>
#include <cmath>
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
    options.title = "cosine raytrace";

    Application app{options};
    auto& renderer = app.renderer();

    // 屏幕空间 quad 网格：顶点只用到 pos
    const gfx::Mesh quad = gfx::make_noise_quad();
    const std::uint32_t quad_mesh = renderer.create_mesh(quad);

    xray::RaytraceScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_assets(quad_mesh);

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

    panel->add(std::make_unique<ui::Label>("光线追踪实验室", 18.0f));

    ui::Dropdown* preset_dd = nullptr;
    ui::Dropdown* scene_dd = nullptr;
    ui::Dropdown* display_dd = nullptr;
    ui::Slider* bounces_slider = nullptr;
    ui::Slider* samples_slider = nullptr;
    ui::Slider* azimuth_slider = nullptr;
    ui::Slider* elevation_slider = nullptr;
    ui::Slider* softness_slider = nullptr;
    ui::Slider* ambient_slider = nullptr;
    ui::Slider* intensity_slider = nullptr;
    ui::Slider* exposure_slider = nullptr;
    ui::Slider* fov_slider = nullptr;
    ui::Checkbox* hud_check = nullptr;

    {
        std::vector<std::string> names;
        for (int i = 0; i < xray::kPresetCount; ++i) names.emplace_back(xray::preset_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        preset_dd = widget.get();
        widget->set_on_change([&](int index) {
            preset_index = index;
            xray::apply_preset(index, scene.config());
            scene.reset();
            if (sync_widgets) sync_widgets();
        });
        make_row("预设", std::move(widget));
    }

    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"1 经典球面", "2 镜面与玻璃", "3 康奈尔盒"}, 0);
        scene_dd = widget.get();
        widget->set_on_change([&](int index) {
            scene.config().scene = index;
            scene.reset();
        });
        make_row("场景", std::move(widget));
    }

    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"最终颜色 Final", "法线 Normal", "弹射次数 Bounce",
                                     "材质 ID Material", "深度 Depth"},
            0);
        display_dd = widget.get();
        widget->set_on_change([&](int index) { scene.config().display = index; });
        make_row("显示", std::move(widget));
    }

    auto add_float_row = [&](const char* label, float xray::RaytraceConfig::* field, float lo,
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

    auto add_int_row = [&](const char* label, int xray::RaytraceConfig::* field, int lo, int hi,
                           ui::Slider** out) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        if (out != nullptr) *out = widget.get();
        widget->set_range(static_cast<float>(lo), static_cast<float>(hi));
        widget->set_step(1.0f);
        widget->set_format("{:.0f}");
        widget->set_value(static_cast<float>(scene.config().*field));
        widget->set_on_change([&scene, field](float value) {
            scene.config().*field = static_cast<int>(std::lround(value));
        });
        make_row(label, std::move(widget));
    };

    add_int_row("最大弹射", &xray::RaytraceConfig::max_bounces, 0, 5, &bounces_slider);
    add_int_row("每像素采样", &xray::RaytraceConfig::samples, 1, 8, &samples_slider);
    add_float_row("光源方位", &xray::RaytraceConfig::light_azimuth, -180.0f, 180.0f, 1.0f,
                  "{:.0f}", &azimuth_slider);
    add_float_row("光源高度", &xray::RaytraceConfig::light_elevation, -10.0f, 89.0f, 1.0f,
                  "{:.0f}", &elevation_slider);
    add_float_row("软阴影", &xray::RaytraceConfig::softness, 0.0f, 1.0f, 0.0f, "{:.2f}",
                  &softness_slider);
    add_float_row("环境光", &xray::RaytraceConfig::ambient, 0.0f, 0.5f, 0.0f, "{:.2f}",
                  &ambient_slider);
    add_float_row("光照强度", &xray::RaytraceConfig::intensity, 0.2f, 2.5f, 0.0f, "{:.2f}",
                  &intensity_slider);
    add_float_row("曝光", &xray::RaytraceConfig::exposure, 0.3f, 2.5f, 0.0f, "{:.2f}",
                  &exposure_slider);
    add_float_row("视场角", &xray::RaytraceConfig::fov, 20.0f, 70.0f, 1.0f, "{:.0f}", &fov_slider);

    {
        auto widget = std::make_unique<ui::Checkbox>("HUD", scene.config().hud);
        hud_check = widget.get();
        widget->set_on_change([&](bool on) { scene.config().hud = on; });
        panel->add(std::move(widget));
    }

    panel->add(std::make_unique<ui::Button>("重置", [&] {
        scene.config() = xray::RaytraceConfig{};
        preset_index = 0;
        scene.reset();
        sync_widgets();
    }));

    auto stats_owned = std::make_unique<ui::Label>("", 13.0f);
    ui::Label* stats_label = stats_owned.get();
    panel->add(std::move(stats_owned));

    sync_widgets = [&] {
        preset_dd->set_selected(preset_index, false);
        scene_dd->set_selected(scene.config().scene, false);
        display_dd->set_selected(scene.config().display, false);
        bounces_slider->set_value(static_cast<float>(scene.config().max_bounces));
        samples_slider->set_value(static_cast<float>(scene.config().samples));
        azimuth_slider->set_value(scene.config().light_azimuth);
        elevation_slider->set_value(scene.config().light_elevation);
        softness_slider->set_value(scene.config().softness);
        ambient_slider->set_value(scene.config().ambient);
        intensity_slider->set_value(scene.config().intensity);
        exposure_slider->set_value(scene.config().exposure);
        fov_slider->set_value(scene.config().fov);
        hud_check->set_checked(scene.config().hud);
    };

    if (const char* preset_env = std::getenv("COSINE_RAYTRACE_PRESET")) {
        preset_index = std::clamp(std::atoi(preset_env), 0, xray::kPresetCount - 1);
        xray::apply_preset(preset_index, scene.config());
    }
    if (const char* scene_env = std::getenv("COSINE_RAYTRACE_SCENE")) {
        scene.config().scene = std::atoi(scene_env);
    }
    if (const char* display_env = std::getenv("COSINE_RAYTRACE_DISPLAY")) {
        scene.config().display = std::atoi(display_env);
    }
    xray::clamp_config(scene.config());
    scene.reset();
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

    const auto set_scene = [&](int index) {
        scene.config().scene = index;
        scene_dd->set_selected(index, false);
        scene.reset();
    };
    const auto set_display = [&](int index) {
        scene.config().display = index;
        display_dd->set_selected(index, false);
    };
    const auto next_preset = [&] {
        preset_index = (preset_index + 1) % xray::kPresetCount;
        xray::apply_preset(preset_index, scene.config());
        scene.reset();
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
                        case KeyCode::Digit1: set_scene(0); break;
                        case KeyCode::Digit2: set_scene(1); break;
                        case KeyCode::Digit3: set_scene(2); break;
                        case KeyCode::D:
                            set_display((scene.config().display + 1) % xray::kDisplayCount);
                            break;
                        case KeyCode::Tab:
                            next_preset();
                            break;
                        case KeyCode::H:
                            scene.config().hud = !scene.config().hud;
                            hud_check->set_checked(scene.config().hud);
                            break;
                        case KeyCode::R:
                            scene.config() = xray::RaytraceConfig{};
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
            std::snprintf(buffer, sizeof(buffer), "%.0f fps   %s   %s   %d/%d",
                          static_cast<double>(app.gfx().stats().fps),
                          xray::scene_name(scene.config().scene),
                          xray::display_name(scene.config().display),
                          scene.config().max_bounces, scene.config().samples);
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
