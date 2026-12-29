#pragma once

#include <glm/glm.hpp>
#include "key_code.hpp"

#include <string>

namespace xel::event
{
struct InputEvent
{
    enum class Type {
        MouseMove,
        MouseButtonDown,
        MouseButtonUp,
        MouseScroll,
        KeyDown,
        KeyUp,
        CharInput,
        ImePreedit,
        ImeCommit,
    };
    Type type = Type::MouseMove;

    glm::vec2 mouse_pos{};
    int   mouse_button = 0;
    float scroll_delta_x = 0.0f;
    float scroll_delta = 0.0f;

    KeyCode  key = KeyCode::Unknown;
    Modifier mods = Modifier::None;
    char32_t codepoint = 0;
    // IME preedit/commit 文本 UTF-8；preedit 为空表示取消/结束组合
    std::string text;

    bool handled = false;
    void consume() { handled = true; }
};
} // namespace xel::event
