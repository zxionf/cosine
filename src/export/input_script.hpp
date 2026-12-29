#pragma once

#include "events/event.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <cstddef>

namespace xel::exporting
{
struct ScriptEvent
{
    std::uint32_t frame = 0;
    event::InputEvent event{};
};

// 帧号驱动的确定性输入脚本：同一份脚本可在实时窗口和离线导出复用
class InputScript
{
public:
    void clear() { events_.clear(); }
    bool empty() const { return events_.empty(); }
    std::size_t size() const { return events_.size(); }
    const std::vector<ScriptEvent>& events() const { return events_; }
    std::vector<ScriptEvent>& events() { return events_; }

    void add(std::uint32_t frame, const event::InputEvent& input);
    void add_move(std::uint32_t frame, glm::vec2 pos, event::Modifier mods = event::Modifier::None);
    void add_mouse_down(std::uint32_t frame, glm::vec2 pos, int button = 0, event::Modifier mods = event::Modifier::None);
    void add_mouse_up(std::uint32_t frame, glm::vec2 pos, int button = 0, event::Modifier mods = event::Modifier::None);
    void add_click(std::uint32_t frame, glm::vec2 pos, int button = 0);
    void add_scroll(std::uint32_t frame, glm::vec2 pos, float delta_x, float delta_y, event::Modifier mods = event::Modifier::None);
    void add_key(std::uint32_t frame, event::KeyCode key, bool down, event::Modifier mods = event::Modifier::None);
    void add_key_down(std::uint32_t frame, event::KeyCode key, event::Modifier mods = event::Modifier::None);
    void add_key_up(std::uint32_t frame, event::KeyCode key, event::Modifier mods = event::Modifier::None);
    void add_char(std::uint32_t frame, char32_t codepoint);
    void add_ime_preedit(std::uint32_t frame, std::string text);
    void add_ime_commit(std::uint32_t frame, std::string text);
    // 从起点按下 线性移动到终点抬起；steps=0 时每帧一个 move
    void add_drag(std::uint32_t start_frame, std::uint32_t end_frame, glm::vec2 start, glm::vec2 end, int button = 0, std::uint32_t steps = 0);

    void sort_stable();
    std::size_t dispatch(std::uint32_t frame,
                         const std::function<void(const event::InputEvent&)>& dispatch_fn) const;

    std::string serialize() const;
    bool parse(std::string_view text, std::string& error);
    bool save_file(const std::string& path, std::string& error) const;
    bool load_file(const std::string& path, std::string& error);

private:
    std::vector<ScriptEvent> events_;
};

// 实时输入录制器：Application::set_input_observer 把窗口事件送进来
class InputScriptRecorder
{
public:
    explicit InputScriptRecorder(std::uint32_t start_frame = 0);

    void set_frame(std::uint32_t frame) { frame_ = frame; }
    std::uint32_t frame() const { return frame_; }
    void record(const event::InputEvent& input);
    const InputScript& script() const { return script_; }
    InputScript& script() { return script_; }
    std::size_t size() const { return script_.size(); }
    void clear();

private:
    std::uint32_t frame_ = 0;
    InputScript script_;
};
} // namespace xel::exporting
