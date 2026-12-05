#include "action.hpp"

#include <algorithm>
#include <cctype>

namespace xel::editor
{
namespace
{
std::string upper(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string_view trim(std::string_view text)
{
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

event::KeyCode parse_key(const std::string& token)
{
    using event::KeyCode;
    if (token.size() == 1) {
        const char c = token.front();
        if (c >= 'A' && c <= 'Z') return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (c - 'A'));
        if (c >= '0' && c <= '9') {
            return static_cast<KeyCode>(static_cast<int>(KeyCode::Digit0) + (c - '0'));
        }
    }
    if (token == "SPACE") return KeyCode::Space;
    if (token == "DELETE" || token == "DEL") return KeyCode::Delete;
    if (token == "ESCAPE" || token == "ESC") return KeyCode::Escape;
    if (token == "ENTER" || token == "RETURN") return KeyCode::Enter;
    if (token == "TAB") return KeyCode::Tab;
    if (token == "BACKSPACE") return KeyCode::Backspace;
    if (token == "HOME") return KeyCode::Home;
    if (token == "END") return KeyCode::End;
    if (token == "PAGEUP") return KeyCode::PageUp;
    if (token == "PAGEDOWN") return KeyCode::PageDown;
    if (token == "LEFT") return KeyCode::Left;
    if (token == "RIGHT") return KeyCode::Right;
    if (token == "UP") return KeyCode::Up;
    if (token == "DOWN") return KeyCode::Down;
    if (token.size() >= 2 && token.front() == 'F') {
        const int index = std::atoi(token.c_str() + 1);
        if (index >= 1 && index <= 12) {
            return static_cast<KeyCode>(static_cast<int>(KeyCode::F1) + (index - 1));
        }
    }
    return KeyCode::Unknown;
}
} // namespace

Shortcut Shortcut::parse(std::string_view text)
{
    Shortcut shortcut;
    // 逐段解析：修饰词累加，最后一段是主键。
    while (!text.empty()) {
        const std::size_t plus = text.find('+');
        const std::string_view raw = plus == std::string_view::npos ? text : text.substr(0, plus);
        const std::string token = upper(trim(raw));
        if (!token.empty()) {
            if (token == "CTRL" || token == "CONTROL") {
                shortcut.mods = shortcut.mods | event::Modifier::Control;
            } else if (token == "SHIFT") {
                shortcut.mods = shortcut.mods | event::Modifier::Shift;
            } else if (token == "ALT" || token == "OPT") {
                shortcut.mods = shortcut.mods | event::Modifier::Alt;
            } else if (token == "SUPER" || token == "CMD" || token == "META" || token == "WIN") {
                shortcut.mods = shortcut.mods | event::Modifier::Super;
            } else {
                shortcut.key = parse_key(token);
            }
        }
        if (plus == std::string_view::npos) break;
        text.remove_prefix(plus + 1);
    }
    return shortcut;
}

bool Shortcut::matches(const event::InputEvent& event) const
{
    return valid() && event.type == event::InputEvent::Type::KeyDown && event.key == key
        && event.mods == mods;
}

void ActionMap::add(Action action)
{
    shortcuts_.push_back(action.shortcut.empty() ? Shortcut{} : Shortcut::parse(action.shortcut));
    actions_.push_back(std::move(action));
}

const Action* ActionMap::find(std::string_view id) const
{
    for (const Action& action : actions_) {
        if (action.id == id) return &action;
    }
    return nullptr;
}

bool ActionMap::run(std::string_view id) const
{
    const Action* action = find(id);
    if (action == nullptr || !action->run) return false;
    if (action->enabled && !action->enabled()) return false;
    action->run();
    return true;
}

bool ActionMap::dispatch(const event::InputEvent& event) const
{
    for (std::size_t i = 0; i < actions_.size(); ++i) {
        if (!shortcuts_[i].matches(event)) continue;
        const Action& action = actions_[i];
        if (action.enabled && !action.enabled()) return false;
        if (action.run) action.run();
        return true;
    }
    return false;
}
} // namespace xel::editor
