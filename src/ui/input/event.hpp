#pragma once

#include "events/key_code.hpp"

#include <glm/glm.hpp>

#include <string>
#include <utility>

namespace xel::ui::input
{
// 派发中的事件：一个值对象 随冒泡链往下传
//
// 与 events::InputEvent 的区别：那是「平台输入」 这是「语义事件」——
// 一个平台事件可能产生多个语义事件（按下 → 点击 → 双击）
// 而且它带 phase / consumed 控件不必靠返回值约定
//
// consumed：已处理 冒泡遇到 true 就停 控件也可以只读不消费（例如只观察）
struct Event
{
    enum class Kind
    {
        // 指针
        MouseMove,
        MouseEnter,
        MouseLeave,
        Hover,
        MouseDown,
        MouseUp,
        Click,
        RightClick,
        DoubleClick,
        LongPress,
        Scroll,
        // 键盘 / 焦点
        KeyDown,
        KeyUp,
        Char,
        ImePreedit,
        ImeCommit,
        FocusGained,
        FocusLost,
    };

    enum class Phase
    {
        Target, // 发给命中目标本身
        Bubble, // 沿 parent 链上溯
    };

    Kind kind = Kind::MouseMove;
    Phase phase = Phase::Target;

    glm::vec2 pos{0.0f, 0.0f};    // 指针位置（UI 逻辑坐标）
    glm::vec2 scroll{0.0f, 0.0f}; // 滚轮增量
    int button = -1;
    event::KeyCode key = event::KeyCode::Unknown;
    event::Modifier mods = event::Modifier::None;
    char32_t codepoint = 0;
    std::string text; // IME preedit/commit UTF-8

    bool consumed = false;
    void consume() { consumed = true; }

    static Event pointer(Kind kind, glm::vec2 pos)
    {
        Event e;
        e.kind = kind;
        e.pos = pos;
        return e;
    }
    static Event button_event(Kind kind, glm::vec2 pos, int button)
    {
        Event e = pointer(kind, pos);
        e.button = button;
        return e;
    }
    static Event wheel(glm::vec2 pos, glm::vec2 delta)
    {
        Event e = pointer(Kind::Scroll, pos);
        e.scroll = delta;
        return e;
    }
    static Event key_event(Kind kind, event::KeyCode code, event::Modifier modifiers)
    {
        Event e;
        e.kind = kind;
        e.key = code;
        e.mods = modifiers;
        return e;
    }
    static Event character(char32_t cp)
    {
        Event e;
        e.kind = Kind::Char;
        e.codepoint = cp;
        return e;
    }
    static Event ime_preedit(std::string text)
    {
        Event e;
        e.kind = Kind::ImePreedit;
        e.text = std::move(text);
        return e;
    }
    static Event ime_commit(std::string text)
    {
        Event e;
        e.kind = Kind::ImeCommit;
        e.text = std::move(text);
        return e;
    }
};
} // namespace xel::ui::input
