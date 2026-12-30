// noise：程序化噪声展示台（GPU 噪声管线 + UI 参数面板）
//
// 左侧是 NoiseCanvas 控件：噪声由引擎在 3D 阶段按它的 bounds 画在它下面 控件只吃交互
// 右侧参数面板（Slider / Dropdown / Checkbox / Button）实时改 NoisePush
//
// 按键：1..6 切噪声类型 / Space 动画开关 / Tab 切合成方式 / D 切显示模式 / N 随机种子
//       R 重置参数 / G 总览（6 种并排）/ Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出

#include "noise_canvas.hpp"
#include "platform/png_writer.hpp"
#include "noise_params.hpp"
#include "noise_presets.hpp"

#include "backend/render_backend.hpp"
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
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
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <random>
#include <string>

namespace
{
using namespace xel;
using namespace xnoise;

constexpr float kPanelWidth = 330.0f;
constexpr float kLabelWidth = 88.0f;
} // namespace

int main()
{
    Application::Options options;
    options.width = 1180;
    options.height = 760;
    options.title = "cosine noise";

    Application app{options};

    NoiseParams params;

    // 左侧画布（fill）+ 右侧固定宽 参数面板
    auto canvas = std::make_unique<NoiseCanvas>(params);
    NoiseCanvas* canvas_ptr = canvas.get();
    auto canvas_owned = std::move(canvas);

    auto panel_owned = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Panel* panel = panel_owned.get();
    panel->set_padding(12.0f);
    panel->set_spacing(6.0f);
    panel->set_cross_align(ui::Align::h_stretch());

    auto splitter = std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    splitter->set_fixed_second(kPanelWidth);
    splitter->set_panes(std::move(canvas_owned), std::move(panel_owned));
    splitter->set_fill(true, true);
    app.ui().root().add(std::move(splitter));


    // 行构造：左标签固定宽 + 右侧控件拉伸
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

    panel->add(std::make_unique<ui::Label>("程序化噪声", 18.0f));


    ui::Dropdown* preset_dd = nullptr;
    ui::Dropdown* type_dd = nullptr;
    ui::Dropdown* compose_dd = nullptr;
    ui::Dropdown* display_dd = nullptr;

    // 预设
    {
        std::vector<std::string> names;
        for (int i = 0; i < kPresetCount; ++i) names.emplace_back(preset_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        preset_dd = widget.get();
        widget->set_on_change([&](int index) {
            apply_preset(index, params);
            if (sync_widgets) sync_widgets();
        });
        make_row("预设", std::move(widget));
    }

    // 噪声类型
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"数值 Value", "柏林 Perlin", "单纯形 Simplex",
                                     "细胞 Worley", "细胞边界 F2-F1", "白噪 White"},
            1);
        type_dd = widget.get();
        widget->set_on_change([&](int index) { params.type = static_cast<NoiseType>(index); });
        make_row("噪声", std::move(widget));
    }

    // 合成方式
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"单层 Single", "分形 fBm", "湍流 Turbulence", "山脊 Ridged"}, 1);
        compose_dd = widget.get();
        widget->set_on_change([&](int index) { params.compose = static_cast<NoiseCompose>(index); });
        make_row("合成", std::move(widget));
    }

    // 显示模式
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"灰度 Gray", "热力 Heat", "等高线 Contour", "起伏 Relief",
                                     "RGB"},
            1);
        display_dd = widget.get();
        widget->set_on_change([&](int index) { params.display = static_cast<NoiseDisplay>(index); });
        make_row("显示", std::move(widget));
    }

    // 数值参数行
    ui::Slider* scale_slider = nullptr;
    ui::Slider* lacunarity_slider = nullptr;
    ui::Slider* gain_slider = nullptr;
    ui::Slider* warp_slider = nullptr;
    ui::Slider* octave_slider = nullptr;
    ui::Slider* contrast_slider = nullptr;
    ui::Slider* bias_slider = nullptr;
    ui::Slider* contour_slider = nullptr;
    ui::Slider* speed_slider = nullptr;
    ui::Slider* seed_slider = nullptr;

    auto add_float_row = [&](const char* label, float NoiseParams::* field, float lo, float hi,
                             float step, const char* format, ui::Slider** out) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        if (out != nullptr) *out = widget.get();
        widget->set_range(lo, hi);
        widget->set_step(step);
        widget->set_format(format);
        widget->set_value(params.*field);
        widget->set_on_change([&params, field](float value) { params.*field = value; });
        make_row(label, std::move(widget));
    };

    add_float_row("缩放", &NoiseParams::scale, 0.5f, 32.0f, 0.0f, "{:.2f}", &scale_slider);
    add_float_row("间隙度", &NoiseParams::lacunarity, 1.2f, 3.5f, 0.0f, "{:.2f}", &lacunarity_slider);
    add_float_row("增益", &NoiseParams::gain, 0.15f, 0.85f, 0.0f, "{:.2f}", &gain_slider);
    add_float_row("域扭曲", &NoiseParams::warp, 0.0f, 1.0f, 0.0f, "{:.2f}", &warp_slider);
    add_float_row("八度", &NoiseParams::octaves, 1.0f, 8.0f, 1.0f, "{:.0f}", &octave_slider);
    add_float_row("对比度", &NoiseParams::contrast, 0.2f, 3.0f, 0.0f, "{:.2f}", &contrast_slider);
    add_float_row("亮度", &NoiseParams::bias, -0.8f, 0.8f, 0.0f, "{:.2f}", &bias_slider);
    add_float_row("等高线", &NoiseParams::contour, 1.0f, 24.0f, 1.0f, "{:.0f}", &contour_slider);
    add_float_row("动画速度", &NoiseParams::anim_speed, 0.0f, 3.0f, 0.0f, "{:.2f}", &speed_slider);
    add_float_row("种子", &NoiseParams::seed, 0.0f, 9999.0f, 1.0f, "{:.0f}", &seed_slider);

    ui::Checkbox* tile_check = nullptr;
    ui::Checkbox* anim_check = nullptr;
    ui::Checkbox* overview_check = nullptr;
    {
        auto widget = std::make_unique<ui::Checkbox>("可平铺（scale 取整）", false);
        tile_check = widget.get();
        widget->set_on_change([&](bool on) { params.tileable = on; });
        panel->add(std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Checkbox>("动画", false);
        anim_check = widget.get();
        widget->set_on_change([&](bool on) { params.animate = on; });
        panel->add(std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Checkbox>("总览（6 种并排）", false);
        overview_check = widget.get();
        widget->set_on_change([&](bool on) { params.overview = on; });
        panel->add(std::move(widget));
    }

    std::mt19937 rng{std::random_device{}()};

    auto randomize_seed = [&] {
        params.seed = static_cast<float>(rng() % 10000);
        if (seed_slider != nullptr) seed_slider->set_value(params.seed);
    };

    auto stats_owned = std::make_unique<ui::Label>("", 13.0f);
    ui::Label* stats_label = stats_owned.get();

    sync_widgets = [&] {
        type_dd->set_selected(static_cast<int>(params.type), false);
        compose_dd->set_selected(static_cast<int>(params.compose), false);
        display_dd->set_selected(static_cast<int>(params.display), false);
        scale_slider->set_value(params.scale);
        lacunarity_slider->set_value(params.lacunarity);
        gain_slider->set_value(params.gain);
        warp_slider->set_value(params.warp);
        octave_slider->set_value(params.octaves);
        contrast_slider->set_value(params.contrast);
        bias_slider->set_value(params.bias);
        contour_slider->set_value(params.contour);
        speed_slider->set_value(params.anim_speed);
        seed_slider->set_value(params.seed);
        tile_check->set_checked(params.tileable);
        anim_check->set_checked(params.animate);
        overview_check->set_checked(params.overview);
    };

    panel->add(std::make_unique<ui::Button>("重置参数", [&] {
        params = NoiseParams{};
        preset_dd->set_selected(0, false);
        sync_widgets();
    }));
    panel->add(std::make_unique<ui::Button>("随机种子", randomize_seed));
    panel->add(std::move(stats_owned));

    // smoke/export: COSINE_NOISE_PRESET=0..3 (cloud/terrain/cells/marble)
    if (const char* preset_env = std::getenv("COSINE_NOISE_PRESET")) {
        const int index = std::clamp(std::atoi(preset_env), 0, kPresetCount - 1);
        apply_preset(index, params);
        preset_dd->set_selected(index, false);
        sync_widgets();
    }
    if (std::getenv("COSINE_NOISE_OVERVIEW") != nullptr) {
        params.overview = true;
        overview_check->set_checked(true);
    }

    // 噪声 quad 的 mesh：只创建一次（Scene3D::noises 通过 MeshId 引用）
    const std::uint32_t quad_mesh = app.renderer().create_mesh(graphics::make_noise_quad());

    auto logical_viewport = [&app] {
        const auto extent = app.window().get_extent();
        return app.display_scale().framebuffer_to_logical(
            {static_cast<float>(extent.width), static_cast<float>(extent.height)});
    };

    auto build_scene = [&](glm::vec4 canvas_rect, glm::vec2 viewport, float time) {
        graphics::Scene3D scene;
        if (params.overview) {
            // 总览：3x2 六块 每块一种噪声 其余参数共用
            const float gap = 4.0f;
            const float tile_w = std::max(1.0f, (canvas_rect.z - gap * 2.0f) / 3.0f);
            const float tile_h = std::max(1.0f, (canvas_rect.w - gap) / 2.0f);
            for (int i = 0; i < 6; ++i) {
                const int col = i % 3;
                const int row = i / 3;
                const glm::vec4 rect{canvas_rect.x + static_cast<float>(col) * (tile_w + gap),
                                     canvas_rect.y + static_cast<float>(row) * (tile_h + gap), tile_w,
                                     tile_h};
                NoiseParams tile = params;
                tile.type = static_cast<NoiseType>(i);
                scene.noises.push_back(graphics::NoiseDraw{quad_mesh, tile.to_push(rect, viewport, time)});
            }
        } else {
            scene.noises.push_back(
                graphics::NoiseDraw{quad_mesh, params.to_push(canvas_rect, viewport, time)});
        }
        return scene;
    };

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.5f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    bool exported = false;
    float elapsed = 0.0f;
    float anim_time = 0.0f;
    float stats_timer = 0.0f;

    app.run([&](float dt) {
        if (params.animate && dt > 0.0f) anim_time += dt;

        for (const auto& event : app.window().events()) {
            if (event.type != xel::event::InputEvent::Type::KeyDown) continue;
            using KeyCode = xel::event::KeyCode;
            switch (event.key) {
                case KeyCode::Digit1:
                case KeyCode::Digit2:
                case KeyCode::Digit3:
                case KeyCode::Digit4:
                case KeyCode::Digit5:
                case KeyCode::Digit6: {
                    const int index = static_cast<int>(event.key) - static_cast<int>(KeyCode::Digit1);
                    params.type = static_cast<NoiseType>(index);
                    type_dd->set_selected(index, false);
                    break;
                }
                case KeyCode::Space:
                    params.animate = !params.animate;
                    anim_check->set_checked(params.animate);
                    break;
                case KeyCode::Tab:
                    params.compose = static_cast<NoiseCompose>((static_cast<int>(params.compose) + 1) % 4);
                    compose_dd->set_selected(static_cast<int>(params.compose), false);
                    break;
                case KeyCode::D:
                    params.display = static_cast<NoiseDisplay>((static_cast<int>(params.display) + 1) % 5);
                    display_dd->set_selected(static_cast<int>(params.display), false);
                    break;
                case KeyCode::N:
                    randomize_seed();
                    break;
                case KeyCode::R:
                    params = NoiseParams{};
                    preset_dd->set_selected(0, false);
                    sync_widgets();
                    break;
                case KeyCode::G:
                    params.overview = !params.overview;
                    overview_check->set_checked(params.overview);
                    break;
                case KeyCode::Escape:
                    app.request_quit();
                    break;
                default:
                    break;
            }
        }

        const glm::vec2 viewport = logical_viewport();
        const ui::Rect box = canvas_ptr->bounds();
        const glm::vec4 canvas_rect{box.pos.x, box.pos.y, box.size.x, box.size.y};
        graphics::Scene3D scene = build_scene(canvas_rect, viewport, anim_time);
        app.set_scene3d(scene);

        // 统计标签每 0.25s 刷一次 避免每帧 set_text 触发重排
        stats_timer += dt;
        if (stats_timer >= 0.25f) {
            stats_timer = 0.0f;
            char buffer[128];
            std::snprintf(buffer, sizeof(buffer), "%.0f fps   canvas %.0fx%.0f   scale %.2f",
                          static_cast<double>(app.gfx().stats().fps),
                          static_cast<double>(box.size.x), static_cast<double>(box.size.y),
                          static_cast<double>(params.scale));
            stats_label->set_text(buffer);
        }

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const graphics::Scene3D shot_scene = build_scene(canvas_rect, viewport, anim_time);
            const auto pixels = app.renderer().capture_scene3d(shot_scene, app.ui().root(), width, height);
            if (xel::backend::write_png(export_path, width, height, pixels)) {
                std::printf("exported %s (%ux%u)\n", export_path.c_str(), width, height);
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    app.renderer().destroy_mesh(quad_mesh);
    return 0;
}
