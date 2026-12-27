// interaction_demo：帧号脚本输入 + 录制/重放 + 确定性音频/混流验证台
//
// 实时：默认播放内置脚本；COSINE_RECORD_INPUT=path 录制真实窗口输入
// 回放/导出：COSINE_INPUT_SCRIPT=path 或内置脚本
// 视频导出：COSINE_EXPORT_VIDEO=out.mp4 COSINE_EXPORT_AUDIO=1

#include "export/input_script.hpp"
#include "export/video_export.hpp"
#include "graphics/shapes.hpp"
#include "ui/style/theme.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <format>
#include <string>

namespace
{
using namespace xel;
using namespace xel::exporting;

constexpr float kPi = 3.14159265358979323846f;

struct DemoState
{
    float time = 0.0f;
    std::uint32_t frame = 0;
    int counter = 0;
    int mode = 0;
    float slider = 0.35f;
    bool audio_on = true;
    std::string text;
};

std::uint32_t env_u32(const char* name, std::uint32_t fallback)
{
    const char* value = std::getenv(name);
    if (value == nullptr || value[0] == '\0') return fallback;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(value, &end, 10);
    if (end == value || *end != '\0' || parsed == 0) return fallback;
    return static_cast<std::uint32_t>(parsed);
}

glm::vec2 export_viewport()
{
    return {static_cast<float>(env_u32("COSINE_EXPORT_WIDTH", 1280u)),
            static_cast<float>(env_u32("COSINE_EXPORT_HEIGHT", 720u))};
}

glm::vec2 logical_window_viewport(const Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

void fill_rect(graphics::DrawList& list, ui::Rect rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    graphics::draw_rect(list, {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y}, color);
}

void stroke_rect(graphics::DrawList& list, ui::Rect rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    graphics::ShapeStyle style = graphics::pixel_style();
    style.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke = color;
    style.stroke_width = 1.0f;
    style.stroke_align = graphics::StrokeAlign::Inside;
    graphics::draw_frame(list, {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y}, 0.0f, style);
}

class InteractionScene final : public graphics::Drawable
{
public:
    explicit InteractionScene(const DemoState& state) : state_(state) {}

    void set_viewport(glm::vec2 size)
    {
        viewport_.x = std::max(1.0f, size.x);
        viewport_.y = std::max(1.0f, size.y);
    }

    void append_to(graphics::DrawList& list) const override
    {
        const float w = viewport_.x;
        const float h = viewport_.y;
        const glm::vec4 background = ui::srgb_hex(0x0E1116);
        const glm::vec4 panel = ui::srgb_hex(0x151A21);
        const glm::vec4 panel_border = ui::srgb_hex(0x303946);
        const glm::vec4 grid = ui::srgb_hex(0x1B222C);
        const glm::vec4 muted = ui::srgb_hex(0x6F7A88);
        glm::vec4 accent = ui::srgb_hex(0xE0923A);
        if (state_.mode == 1) accent = ui::srgb_hex(0x62A7F5);
        else if (state_.mode == 2) accent = ui::srgb_hex(0x72C98B);
        const glm::vec4 blue = ui::srgb_hex(0x6FA8FF);

        fill_rect(list, {{0.0f, 0.0f}, {w, h}}, background);
        fill_rect(list, {{0.0f, 0.0f}, {w, 48.0f}}, panel);
        fill_rect(list, {{0.0f, 48.0f}, {w, 1.0f}}, panel_border);
        fill_rect(list, {{0.0f, h - 32.0f}, {w, 32.0f}}, panel);
        fill_rect(list, {{0.0f, h - 32.0f}, {w, 1.0f}}, panel_border);

        const ui::Rect left{{12.0f, 58.0f}, {292.0f, std::max(160.0f, std::min(h - 104.0f, 380.0f))}};
        fill_rect(list, left, panel);
        stroke_rect(list, left, panel_border);

        const float right_x = 316.0f;
        const float right_y = 58.0f;
        const ui::Rect right{{right_x, right_y},
                             {std::max(120.0f, w - right_x - 12.0f),
                              std::max(120.0f, h - right_y - 44.0f)}};
        fill_rect(list, right, panel);
        stroke_rect(list, right, panel_border);

        for (float x = right.pos.x + 24.0f; x < right.right(); x += 32.0f) {
            fill_rect(list, {{x, right.pos.y + 1.0f}, {1.0f, right.size.y - 2.0f}}, grid);
        }
        for (float y = right.pos.y + 24.0f; y < right.bottom(); y += 32.0f) {
            fill_rect(list, {{right.pos.x + 1.0f, y}, {right.size.x - 2.0f, 1.0f}}, grid);
        }

        const float right_cx = right.pos.x + right.size.x * 0.5f;
        const float right_cy = right.pos.y + right.size.y * 0.40f;
        const float radius = std::max(22.0f, std::min(right.size.x, right.size.y) * 0.20f);
        graphics::ShapeStyle ring_style = graphics::smooth_style();
        ring_style.snap_physical = true;
        ring_style.stroke = blue;
        ring_style.stroke_width = 2.0f;
        ring_style.stroke_align = graphics::StrokeAlign::Inside;
        graphics::draw_ring(list, {right_cx, right_cy}, radius, ring_style);

        const float angle = state_.time * (0.9f + state_.slider * 2.1f) +
                            static_cast<float>(state_.mode) * 1.1f - kPi * 0.5f;
        const glm::vec2 pointer_end{right_cx + std::cos(angle) * radius * 0.82f,
                                    right_cy + std::sin(angle) * radius * 0.82f};
        graphics::ShapeStyle line_style = graphics::pixel_style();
        line_style.stroke = accent;
        line_style.stroke_width = 4.0f;
        line_style.stroke_align = graphics::StrokeAlign::Center;
        graphics::draw_line(list, {right_cx, right_cy}, pointer_end, line_style);
        fill_rect(list, {{right_cx - 5.0f, right_cy - 5.0f}, {10.0f, 10.0f}}, accent);

        // 计数器方块：直接反映脚本点击次数
        const int blocks = std::clamp(state_.counter, 0, 12);
        for (int i = 0; i < blocks; ++i) {
            fill_rect(list, {{right.pos.x + 16.0f + static_cast<float>(i) * 18.0f,
                              right.pos.y + 16.0f},
                             {12.0f, 12.0f}},
                      accent);
        }

        // 音频波形条：受 slider 与 audio checkbox 影响
        const float bars_top = right.bottom() - 52.0f;
        const float bars_height = 36.0f;
        const int bar_count = std::clamp(static_cast<int>(right.size.x / 12.0f), 8, 48);
        const float bar_w = std::max(3.0f, (right.size.x - 32.0f) / static_cast<float>(bar_count) - 4.0f);
        for (int i = 0; i < bar_count; ++i) {
            const float phase = state_.time * (2.5f + state_.slider * 3.0f) +
                                static_cast<float>(i) * 0.55f +
                                static_cast<float>(state_.counter) * 0.17f;
            const float wave = state_.audio_on
                                   ? (0.15f + 0.85f * std::fabs(std::sin(phase)))
                                   : 0.04f;
            const float amplitude = (0.25f + 0.75f * state_.slider) * wave * bars_height;
            const float x = right.pos.x + 16.0f + static_cast<float>(i) *
                            ((right.size.x - 32.0f) / static_cast<float>(bar_count));
            const glm::vec4 color = state_.audio_on
                                        ? ((i % 2 == 0) ? accent : blue)
                                        : muted;
            fill_rect(list, {{x, bars_top + (bars_height - amplitude) * 0.5f},
                             {bar_w, amplitude}},
                      color);
        }
        fill_rect(list, {{right.pos.x + 16.0f, bars_top - 6.0f},
                         {right.size.x - 32.0f, 1.0f}},
                  panel_border);

        // 右侧模式色块
        fill_rect(list, {{right.right() - 54.0f, right.pos.y + 14.0f}, {10.0f, 10.0f}}, accent);
        fill_rect(list, {{right.right() - 40.0f, right.pos.y + 14.0f}, {10.0f, 10.0f}}, blue);
        fill_rect(list, {{right.right() - 26.0f, right.pos.y + 14.0f}, {10.0f, 10.0f}},
                  state_.audio_on ? accent : muted);

        stroke_rect(list, {{0.0f, 0.0f}, {w, h}}, panel_border);
    }

    graphics::TextureHandle texture() const override { return graphics::kFontTexture; }

private:
    const DemoState& state_;
    glm::vec2 viewport_{1280.0f, 720.0f};
};

glm::vec2 node_center(const ui::Node& node)
{
    const ui::Rect bounds = node.bounds();
    return {bounds.pos.x + bounds.size.x * 0.5f, bounds.pos.y + bounds.size.y * 0.5f};
}

void build_demo_script(InputScript& script, const ui::Node& count_button, const ui::Node& mode_button,
                       const ui::Node& slider, const ui::Node& text_input,
                       const ui::Node& checkbox)
{
    const glm::vec2 count_pos = node_center(count_button);
    const glm::vec2 mode_pos = node_center(mode_button);
    const ui::Rect slider_bounds = slider.bounds();
    const glm::vec2 slider_start{slider_bounds.pos.x + slider_bounds.size.x * 0.20f,
                                slider_bounds.pos.y + slider_bounds.size.y * 0.5f};
    const glm::vec2 slider_end{slider_bounds.pos.x + slider_bounds.size.x * 0.84f,
                              slider_bounds.pos.y + slider_bounds.size.y * 0.5f};

    script.add_move(10, count_pos);
    script.add_click(24, count_pos);
    script.add_click(38, count_pos);
    script.add_move(54, mode_pos);
    script.add_click(68, mode_pos);
    script.add_drag(80, 100, slider_start, slider_end, 0, 10);
    script.add_click(112, node_center(text_input));
    script.add_char(118, U'X');
    script.add_char(119, U'E');
    script.add_char(120, U'L');
    script.add_char(121, U'3');
    script.add_key_down(128, event::KeyCode::Backspace);
    script.add_key_up(129, event::KeyCode::Backspace);
    script.add_char(132, U'!');
    script.add_move(142, node_center(checkbox));
    script.sort_stable();
}
} // namespace

int main()
{
    try {
        xel::Application::Options options;
        options.width = 1120;
        options.height = 760;
        options.title = "interaction_demo - cosine phase 3";
        xel::Application app{options};

        DemoState state;
        InteractionScene scene{state};
        app.set_overlay(&scene);

        ui::UIRoot& root = app.ui().root();

        auto title_owner = std::make_unique<ui::Label>("COSINE PHASE 3 / SCRIPTED INPUT + AUDIO");
        auto* title = title_owner.get();
        title->set_pos(16.0f, 12.0f);
        title->set_text_size(18.0f);
        root.add(std::move(title_owner));

        auto section_owner = std::make_unique<ui::Label>("INPUT SCRIPT / RECORD / REPLAY");
        auto* section = section_owner.get();
        section->set_pos(24.0f, 64.0f);
        section->set_text_size(12.0f);
        section->set_text_color(ui::srgb_hex(0x8E99A8));
        root.add(std::move(section_owner));

        auto count_button_owner = std::make_unique<ui::Button>("COUNT +1");
        auto* count_button = count_button_owner.get();
        count_button->set_pos(24.0f, 86.0f);
        count_button->set_on_click([&state] { ++state.counter; });
        root.add(std::move(count_button_owner));

        auto mode_button_owner = std::make_unique<ui::Button>("TOGGLE MODE");
        auto* mode_button = mode_button_owner.get();
        mode_button->set_pos(24.0f, 126.0f);
        mode_button->set_on_click([&state] { state.mode = (state.mode + 1) % 3; });
        root.add(std::move(mode_button_owner));

        auto counter_owner = std::make_unique<ui::Label>("counter 0 / mode 0");
        auto* counter_label = counter_owner.get();
        counter_label->set_pos(24.0f, 168.0f);
        counter_label->set_text_size(13.0f);
        root.add(std::move(counter_owner));

        auto slider_owner = std::make_unique<ui::Slider>(240.0f);
        auto* slider = slider_owner.get();
        slider->set_pos(24.0f, 196.0f);
        slider->set_range(0.0f, 1.0f);
        slider->set_step(0.05f);
        slider->set_value(state.slider);
        slider->set_on_change([&state](float value) { state.slider = value; });
        root.add(std::move(slider_owner));

        auto input_owner = std::make_unique<ui::TextInput>("", 240.0f);
        auto* text_input = input_owner.get();
        text_input->set_pos(24.0f, 242.0f);
        text_input->set_on_change([&state](const std::string& value) { state.text = value; });
        root.add(std::move(input_owner));

        auto checkbox_owner = std::make_unique<ui::Checkbox>("AUDIO TONE", true);
        auto* checkbox = checkbox_owner.get();
        checkbox->set_pos(24.0f, 292.0f);
        checkbox->set_on_change([&state](bool checked) { state.audio_on = checked; });
        root.add(std::move(checkbox_owner));

        auto status_owner = std::make_unique<ui::Label>("");
        auto* status_label = status_owner.get();
        status_label->set_pos(24.0f, 334.0f);
        status_label->set_text_size(11.0f);
        status_label->set_text_color(ui::srgb_hex(0x8E99A8));
        root.add(std::move(status_owner));

        // 先完成首轮布局 让脚本坐标与控件几何一致
        app.ui().tick(0.0f);

        const bool video_export = exporting::video_export_requested();
        const bool recording_live =
            !video_export && std::getenv("COSINE_RECORD_INPUT") != nullptr &&
            std::getenv("COSINE_RECORD_INPUT")[0] != '\0';
        InputScript script;
        bool have_script = false;
        if (const char* path = std::getenv("COSINE_INPUT_SCRIPT")) {
            if (path[0] != '\0') {
                std::string script_error;
                if (!script.load_file(path, script_error)) {
                    std::fprintf(stderr, "interaction_demo: %s\n", script_error.c_str());
                    return 1;
                }
                have_script = true;
            }
        }
        if (!have_script && !recording_live) {
            build_demo_script(script, *count_button, *mode_button, *slider, *text_input,
                              *checkbox);
            have_script = true;
        }

        InputScriptRecorder recorder;
        if (recording_live) {
            app.set_input_observer([&](std::uint32_t frame, const event::InputEvent& input_event) {
                recorder.set_frame(frame);
                recorder.record(input_event);
            });
        }

        auto update_labels = [&] {
            counter_label->set_text(
                std::format("counter {} / mode {}", state.counter, state.mode));
            status_label->set_text(std::format(
                "frame {:04d}  t={:.3f}s  slider={:.2f}  audio={}",
                state.frame, state.time, state.slider, state.audio_on ? "on" : "mute"));
        };
        update_labels();

        // 音频回调与视频 update 共用导出会话时间轴 不读取实时音频设备
        app.set_audio_fill([&state](const AudioFrameTime& at, std::int16_t* out) {
            if (!state.audio_on) return;
            const std::uint32_t channels = at.format.channels;
            const double rate = static_cast<double>(at.format.sample_rate);
            const double freq =
                196.0 + 330.0 * static_cast<double>(state.slider) +
                18.0 * static_cast<double>(state.counter % 7);
            const double amplitude = 0.20;
            for (std::uint32_t i = 0; i < at.sample_count; ++i) {
                const double t = static_cast<double>(at.sample_start + i) / rate;
                const double phase = t * 6.283185307179586 * freq;
                const double carrier = std::sin(phase) + 0.28 * std::sin(phase * 2.0);
                const double left = std::clamp(carrier * amplitude, -1.0, 1.0);
                const double right_phase = phase + (state.mode == 0 ? 0.0 : 0.45);
                const double right =
                    std::clamp((std::sin(right_phase) + 0.28 * std::sin(right_phase * 2.0)) *
                                   amplitude,
                               -1.0, 1.0);
                if (channels == 1) {
                    out[i] = static_cast<std::int16_t>(std::lround(left * 32767.0));
                } else {
                    out[i * 2] = static_cast<std::int16_t>(std::lround(left * 32767.0));
                    out[i * 2 + 1] = static_cast<std::int16_t>(std::lround(right * 32767.0));
                }
            }
        });

        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            if (png[0] != '\0') {
                const glm::vec2 size = export_viewport();
                scene.set_viewport(size);
                state.time = 0.0f;
                state.frame = 0;
                if (have_script) {
                    script.dispatch(0, [&](const event::InputEvent& input_event) {
                        app.ui().dispatch(input_event);
                    });
                }
                update_labels();
                const bool ok = app.save_png(png, static_cast<std::uint32_t>(size.x),
                                             static_cast<std::uint32_t>(size.y));
                std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                return ok ? 0 : 1;
            }
        }

        const glm::vec2 fixed_export_size = export_viewport();
        scene.set_viewport(video_export ? fixed_export_size : logical_window_viewport(app));

        const int code = app.run_frames([&](const exporting::FrameTime& time) {
            state.time = time.time;
            state.frame = time.frame_index;
            if (have_script) {
                script.dispatch(time.frame_index, [&](const event::InputEvent& input_event) {
                    app.ui().dispatch(input_event);
                });
            }
            update_labels();
            scene.set_viewport(video_export ? fixed_export_size : logical_window_viewport(app));
            app.set_overlay(&scene);
        });

        if (recording_live) {
            const char* record_path = std::getenv("COSINE_RECORD_INPUT");
            std::string save_error;
            if (record_path != nullptr && record_path[0] != '\0' &&
                !recorder.script().save_file(record_path, save_error)) {
                std::fprintf(stderr, "interaction_demo: %s\n", save_error.c_str());
                return 1;
            }
            if (record_path != nullptr) {
                std::printf("recorded %zu input events to %s\n", recorder.size(), record_path);
            }
        }
        return code;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "interaction_demo fatal: %s\n", error.what());
        return 1;
    }
}
