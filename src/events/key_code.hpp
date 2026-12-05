#pragma once

#include <cstdint>

namespace xel::event
{
enum class KeyCode : int
{
    Unknown = 0,
    Tab,
    Enter,
    KeypadEnter,
    Space,
    Backspace,
    Delete,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
    Escape,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    // A..Z 连续：快捷键解析与平台映射可以按偏移算。
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0,
    Digit1,
    Digit2,
    Digit3,
    Digit4,
    Digit5,
    Digit6,
    Digit7,
    Digit8,
    Digit9,
    Minus,
    Equal,
    LeftBracket,
    RightBracket,
};

enum class Modifier : std::uint32_t
{
    None    = 0,
    Shift   = 1u << 0,
    Control = 1u << 1,
    Alt     = 1u << 2,
    Super   = 1u << 3,
};

inline Modifier operator|(Modifier a, Modifier b)
{
    return static_cast<Modifier>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}

inline bool has_modifier(Modifier mods, Modifier bit)
{
    return (static_cast<std::uint32_t>(mods) & static_cast<std::uint32_t>(bit)) != 0;
}
} // namespace xel::event
