#include "status_bar.hpp"

#include "shell/metrics.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/tone_dot.hpp"

#include <format>
#include <utility>

namespace xel::editor
{
StatusBar::StatusBar()
{
    auto panel = std::make_unique<ui::Panel>(0.0f, 0.0f, 1280.0f, metrics::kStatusHeight);
    panel->set_padding(0.0f);
    panel->set_spacing(0.0f);
    panel->set_min_size({0.0f, metrics::kStatusHeight});
    panel->set_max_size({1.0e6f, metrics::kStatusHeight});

    auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, metrics::kStatusHeight);
    row->set_padding(8.0f);
    row->set_spacing(16.0f);
    row->set_cross_align(ui::Align::center_left());
    row->set_fill(true, true);

    auto message_dot = std::make_unique<ui::ToneDot>(8.0f);
    tone_dot_ = message_dot.get();
    row->add(std::move(message_dot));

    auto message = std::make_unique<ui::Label>("ready", 14.0f);
    message_ = message.get();
    row->add(std::move(message));

    auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push->set_flex_grow(1.0f);
    row->add(std::move(push));

    auto project_dot = std::make_unique<ui::ToneDot>(8.0f);
    project_dot_ = project_dot.get();
    row->add(std::move(project_dot));

    auto project = std::make_unique<ui::Label>("untitled", 14.0f);
    project_ = project.get();
    row->add(std::move(project));

    auto time = std::make_unique<ui::Label>("0.00 / 0.00 s", 14.0f);
    time_ = time.get();
    row->add(std::move(time));

    auto fps = std::make_unique<ui::Label>("-- fps", 14.0f);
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
    if (time_ != nullptr) time_->set_text(std::format("{:.2f} / {:.2f} s", seconds, duration));
}

void StatusBar::set_fps(float fps)
{
    if (fps_ != nullptr) {
        fps_->set_text(fps > 0.0f ? std::format("{:.0f} fps", fps) : std::string{"-- fps"});
    }
}
} // namespace xel::editor
