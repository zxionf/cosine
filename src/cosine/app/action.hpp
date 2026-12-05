#pragma once

#include "events/event.hpp"
#include "events/key_code.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace xel::editor
{
// 快捷键：修饰键 + 主键。文本形式如 "Ctrl+Shift+S" / "Space" / "Delete"。
struct Shortcut
{
    event::Modifier mods = event::Modifier::None;
    event::KeyCode key = event::KeyCode::Unknown;

    bool valid() const { return key != event::KeyCode::Unknown; }
    bool matches(const event::InputEvent& event) const;

    static Shortcut parse(std::string_view text);
};

// 一个可执行动作。菜单、工具栏、快捷键共用同一份定义。
struct Action
{
    std::string id;
    std::string label;
    std::string shortcut;              // 菜单里显示，同时用于解析
    std::function<bool()> enabled;     // 空 = 总是可用
    std::function<void()> run;
};

class ActionMap
{
public:
    void add(Action action);

    const Action* find(std::string_view id) const;
    bool run(std::string_view id) const;

    // KeyDown 匹配快捷键；禁用或未匹配返回 false（让事件继续走控件树）。
    bool dispatch(const event::InputEvent& event) const;

    const std::vector<Action>& actions() const { return actions_; }
    const std::vector<Shortcut>& shortcuts() const { return shortcuts_; }

private:
    std::vector<Action> actions_;
    std::vector<Shortcut> shortcuts_; // 与 actions_ 平行
};
} // namespace xel::editor
