#pragma once

#include "ui/node.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/style/style_types.hpp"
#include "ui/widgets/primitives/label.hpp"

#include <memory>
#include <optional>
#include <string>

namespace xel::ui { class ToneDot; }

namespace xel::editor
{
// 状态栏：左侧消息（弹性）+ 右侧分段（项目 · 时间 · FPS）
class StatusBar
{
public:
    StatusBar();
    ~StatusBar();

    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }

    void set_message(std::string text, std::optional<ui::Tone> tone = std::nullopt);
    void set_project(std::string name, bool dirty);
    void set_time(float seconds, float duration);
    void set_fps(float fps);

private:
    std::unique_ptr<ui::Node> owned_;
    ui::ToneDot* tone_dot_ = nullptr;
    ui::Label* message_ = nullptr;
    ui::ToneDot* project_dot_ = nullptr;
    ui::Label* project_ = nullptr;
    ui::Label* time_ = nullptr;
    ui::Label* fps_ = nullptr;
    bool has_time_ = false;
    float last_time_ = 0.0f;
    float last_duration_ = 0.0f;
    int fps_counter_ = 0;
    int last_fps_ = -2;
};
} // namespace xel::editor
