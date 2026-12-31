#include "status_bar.hpp"

#include "shell/metrics.hpp"

#include <cmath>
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/tone_dot.hpp"

#include <format>
#include <utility>

namespace xel::editor
{
StatusBar::StatusBar()
{
    auto panel = std::make_unique<ui::Panel>(0.0f, 0.0f, 1280.0f, metrics::kStatusHeight);
    panel->set_surface_style(ui::Panel::SurfaceStyle::Chrome);
    panel->set_padding(0.0f);
    panel->set_spacing(0.0f);
    panel->set_min_size({0.0f, metrics::kStatusHeight});
    panel->set_max_size({1.0e6f, metrics::kStatusHeight});

    auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, metrics::kStatusHeight);
    row->set_padding({10.0f, 0.0f, 10.0f, 0.0f});
    row->set_spacing(10.0f);
    row->set_cross_align(ui::Align::center_left());
    row->set_fill(true, true);

    auto message_dot = std::make_unique<ui::ToneDot>(8.0f);
    tone_dot_ = message_dot.get();
    row->add(std::move(message_dot));

    auto message = std::make_unique<ui::Label>("ready", ui::theme().small_text_size);
    message_ = message.get();
    row->add(std::move(message));

    const auto add_sep = [&row] {
        const auto& t = ui::theme();
        auto sep = std::make_unique<ui::ColorRect>(
            0.0f, 0.0f, 1.0f, 12.0f,
            glm::vec4{t.panel_border.r, t.panel_border.g, t.panel_border.b, 0.75f});
        sep->set_min_size({1.0f, 12.0f});
        row->add(std::move(sep));
    };

    auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push->set_flex_grow(1.0f);
    row->add(std::move(push));

    auto project_dot = std::make_unique<ui::ToneDot>(8.0f);
    project_dot_ = project_dot.get();
    row->add(std::move(project_dot));

    add_sep();
    auto project = std::make_unique<ui::Label>("untitled", ui::theme().small_text_size);
    project->set_text_color(ui::theme().text_muted);
    project_ = project.get();
    row->add(std::move(project));

    add_sep();
    auto time = std::make_unique<ui::Label>("0.00 / 0.00 s", ui::theme().small_text_size);
    time->set_text_color(ui::theme().text_muted);
    time_ = time.get();
    row->add(std::move(time));

    add_sep();
    auto fps = std::make_unique<ui::Label>("-- fps", ui::theme().small_text_size);
    fps->set_text_color(ui::theme().text_muted);
    fps_ = fps.get();
    row->add(std::move(fps));

    panel->add(std::move(row));
    owned_ = std::move(panel);
}

StatusBar::~StatusBar() = default;

void StatusBar::set_message(std::string text, std::optional<ui::Tone> tone)
{
    if (message_ != nullptr) {
        message_->set_text(std::move(text));
        message_->set_text_tone(tone);
    }
    if (tone_dot_ != nullptr) tone_dot_->set_tone(tone);
}

void StatusBar::set_project(std::string name, bool dirty)
{
    if (project_ != nullptr) project_->set_text(std::move(name));
    if (project_dot_ != nullptr) {
        project_dot_->set_tone(dirty ? std::optional<ui::Tone>{ui::Tone::Warning}
                                     : std::nullopt);
    }
}
void StatusBar::set_time(float seconds, float duration)
{
    // 时间标签每帧变化会触发整树重排：限制到 20Hz 文本更新
    if (has_time_ && duration == last_duration_ &&
        std::fabs(seconds - last_time_) < 0.05f) {
        return;
    }
    has_time_ = true;
    last_time_ = seconds;
    last_duration_ = duration;
    if (time_ != nullptr) time_->set_text(std::format("{:.2f} / {:.2f} s", seconds, duration));
}

void StatusBar::set_fps(float fps)
{
    // FPS 读数按约 15 帧节流 避免 59/60 抖动每次变化都触发重排
    ++fps_counter_;
    if (last_fps_ != -2 && fps_counter_ < 15) return;
    fps_counter_ = 0;
    const int shown = fps > 0.0f ? static_cast<int>(std::lround(fps)) : -1;
    if (shown == last_fps_) return;
    last_fps_ = shown;
    if (fps_ != nullptr) {
        fps_->set_text(shown >= 0 ? std::format("{} fps", shown) : std::string{"-- fps"});
    }
}
} // namespace xel::editor
