// digit_cnn：手写数字识别 demo（CPU 前向推理 画板 + 概率 + 特征图）
//
// 快捷键：C 清空 / H 下一个示例 / 0..9 载入对应示例 / R 重置 / Esc 退出
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_EXPORT_DELAY=秒；COSINE_CNN_SAMPLE=0..9 初始载入示例

#include "cnn_model.hpp"
#include "platform/png_writer.hpp"
#include "cnn_view.hpp"
#include "digit_canvas.hpp"

#include "backend/render_backend.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace xel;

constexpr float kPanelWidth = 330.0f;
constexpr float kLabelWidth = 84.0f;

glm::vec2 logical_viewport(const Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}
} // namespace

int main()
{
    Application::Options options;
    options.width = 1180;
    options.height = 760;
    options.title = "cosine digit cnn";

    Application app{options};
    auto& renderer = app.renderer();

    xdigit::CnnModel model;
    std::string model_error;
    const bool model_loaded = model.load("cnn/mnist_cnn.bin", model_error);
    std::vector<xdigit::DigitSample> samples;
    std::string sample_error;
    const bool samples_loaded =
        xdigit::CnnModel::load_samples("cnn/digit_samples.bin", samples, sample_error);

    xdigit::CnnOutput output{};
    float inference_ms = 0.0f;
    int sample_index = 0;
    bool show_features = true;
    float brush_px = 18.0f;

    auto canvas = std::make_unique<xdigit::DigitCanvas>();
    auto* canvas_ptr = canvas.get();
    canvas_ptr->set_output(&output);
    canvas_ptr->set_brush_px(brush_px);
    canvas_ptr->set_show_features(show_features);
    canvas_ptr->set_fill(true, true);

    auto panel_owned = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Panel* panel = panel_owned.get();
    panel->set_padding(12.0f);
    panel->set_spacing(6.0f);
    panel->set_cross_align(ui::Align::h_stretch());

    auto splitter = std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    splitter->set_fixed_second(kPanelWidth);
    splitter->set_panes(std::move(canvas), std::move(panel_owned));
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

    panel->add(std::make_unique<ui::Label>("手写数字识别", 18.0f));
    auto subtitle = std::make_unique<ui::Label>("MNIST CNN / 纯 C++ 前向推理", 12.0f);
    subtitle->set_text_color(ui::srgb_hex(0x98A3B3));
    panel->add(std::move(subtitle));

    auto pred_view = std::make_unique<xdigit::PredictionView>(122.0f);
    pred_view->set_output(&output);
    panel->add(std::move(pred_view));

    panel->add(std::make_unique<ui::Label>("各类别概率", 14.0f));
    auto prob_view = std::make_unique<xdigit::ProbabilityView>(184.0f);
    prob_view->set_output(&output);
    panel->add(std::move(prob_view));

    ui::Button* sample_button = nullptr;
    std::function<void(int)> load_sample;
    std::function<void()> run_inference;
    std::function<void()> reset_all;

    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto clear_btn = std::make_unique<ui::Button>("清空 C", [&]() { canvas_ptr->clear(); });
        clear_btn->set_flex_grow(1.0f);
        row->add(std::move(clear_btn));
        auto sample_btn = std::make_unique<ui::Button>("载入示例 0", [&]() {
            if (samples_loaded && !samples.empty()) load_sample((sample_index + 1) %
                                                                 static_cast<int>(samples.size()));
        });
        sample_button = sample_btn.get();
        sample_btn->set_flex_grow(1.0f);
        row->add(std::move(sample_btn));
        panel->add(std::move(row));
    }

    {
        auto slider = std::make_unique<ui::Slider>(160.0f);
        slider->set_range(6.0f, 40.0f);
        slider->set_step(1.0f);
        slider->set_format("{:.0f} px");
        slider->set_value(brush_px);
        slider->set_on_change([&](float value) {
            brush_px = value;
            canvas_ptr->set_brush_px(value);
        });
        make_row("笔画粗细", std::move(slider));
    }

    ui::Checkbox* feature_check = nullptr;
    {
        auto check = std::make_unique<ui::Checkbox>("显示特征图", show_features, [&](bool checked) {
            show_features = checked;
            canvas_ptr->set_show_features(checked);
        });
        feature_check = check.get();
        panel->add(std::move(check));
    }

    auto model_label = std::make_unique<ui::Label>("", 12.0f);
    auto* model_label_ptr = model_label.get();
    if (model_loaded) {
        std::string text = "参数量 26,698 / 权重已加载";
        if (!samples_loaded) text += " / 示例缺失";
        model_label_ptr->set_text(text);
    } else {
        model_label_ptr->set_text("模型加载失败: " + model_error);
    }
    model_label->set_wrap(true);
    model_label->set_text_color(ui::srgb_hex(0x98A3B3));
    panel->add(std::move(model_label));

    auto stats_label = std::make_unique<ui::Label>("fps --   推理 -- ms", 12.0f);
    auto* stats_label_ptr = stats_label.get();
    stats_label->set_text_color(ui::srgb_hex(0x98A3B3));
    panel->add(std::move(stats_label));

    auto hint = std::make_unique<ui::Label>("C 清空   H 示例   0-9 指定示例   R 重置   Esc 退出", 12.0f);
    hint->set_wrap(true);
    hint->set_text_color(ui::srgb_hex(0x6B7585));
    panel->add(std::move(hint));

    run_inference = [&]() {
        inference_ms = 0.0f;
        if (!model_loaded || !canvas_ptr->has_ink()) {
            output = xdigit::CnnOutput{};
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        output = model.infer(canvas_ptr->input());
        const auto stop = std::chrono::steady_clock::now();
        inference_ms = std::chrono::duration<float, std::milli>(stop - start).count();
    };
    canvas_ptr->on_commit = [&]() { run_inference(); };

    load_sample = [&](int index) {
        if (!samples_loaded || samples.empty()) return;
        const int count = static_cast<int>(samples.size());
        sample_index = ((index % count) + count) % count;
        canvas_ptr->load_sample(samples[static_cast<std::size_t>(sample_index)]);
        if (sample_button != nullptr) {
            sample_button->set_label("载入示例 " + std::to_string(
                samples[static_cast<std::size_t>(sample_index)].label));
        }
    };
    reset_all = [&]() {
        brush_px = 18.0f;
        show_features = true;
        canvas_ptr->set_brush_px(brush_px);
        canvas_ptr->set_show_features(show_features);
        if (feature_check != nullptr) feature_check->set_checked(show_features);
        if (sample_button != nullptr) {
            if (samples_loaded && !samples.empty()) {
                sample_button->set_label("载入示例 " +
                    std::to_string(samples[static_cast<std::size_t>(sample_index)].label));
            } else {
                sample_button->set_label("载入示例");
            }
        }
        canvas_ptr->clear();
    };

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.4f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    const char* sample_env = std::getenv("COSINE_CNN_SAMPLE");
    const bool has_sample_env = sample_env != nullptr && sample_env[0] != '\0';
    if ((!export_path.empty() || has_sample_env) && samples_loaded && !samples.empty()) {
        int requested = has_sample_env ? std::atoi(sample_env) : 0;
        requested = std::clamp(requested, 0, static_cast<int>(samples.size()) - 1);
        load_sample(requested);
    }

    bool exported = false;
    float elapsed = 0.0f;
    float stats_timer = 0.0f;
    app.run([&](float dt) {
        using event::InputEvent;
        using event::KeyCode;
        for (const auto& input_event : app.window().events()) {
            if (input_event.type != InputEvent::Type::KeyDown) continue;
            switch (input_event.key) {
                case KeyCode::C:
                    canvas_ptr->clear();
                    break;
                case KeyCode::H:
                    if (samples_loaded && !samples.empty()) {
                        load_sample((sample_index + 1) % static_cast<int>(samples.size()));
                    }
                    break;
                case KeyCode::Digit0:
                case KeyCode::Digit1:
                case KeyCode::Digit2:
                case KeyCode::Digit3:
                case KeyCode::Digit4:
                case KeyCode::Digit5:
                case KeyCode::Digit6:
                case KeyCode::Digit7:
                case KeyCode::Digit8:
                case KeyCode::Digit9: {
                    const int digit = static_cast<int>(input_event.key) -
                                      static_cast<int>(KeyCode::Digit0);
                    load_sample(digit);
                    break;
                }
                case KeyCode::R:
                    reset_all();
                    break;
                case KeyCode::Escape:
                    app.request_quit();
                    break;
                default:
                    break;
            }
        }

        stats_timer += dt;
        if (stats_timer >= 0.25f) {
            stats_timer = 0.0f;
            char buffer[160];
            std::snprintf(buffer, sizeof(buffer), "%.0f fps   推理 %.2f ms   模型 %d/10",
                          static_cast<double>(app.gfx().stats().fps),
                          static_cast<double>(inference_ms), model_loaded ? 1 : 0);
            stats_label_ptr->set_text(buffer);
        }

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const glm::vec2 viewport = logical_viewport(app);
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const auto pixels = renderer.capture(app.ui().root(), width, height);
            if (backend::write_png(export_path, width, height, pixels)) {
                std::printf("exported %s (%ux%u)\n", export_path.c_str(), width, height);
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    return 0;
}
