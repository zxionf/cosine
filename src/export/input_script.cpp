#include "export/input_script.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace xel::exporting
{
namespace
{
constexpr std::string_view kHeader = "cosine-input-script 1";

std::string modifiers_to_string(event::Modifier mods)
{
    const auto bits = static_cast<std::uint32_t>(mods);
    if (bits == 0) return "none";
    std::string out;
    const auto append = [&](std::uint32_t bit, const char* name) {
        if ((bits & bit) == 0) return;
        if (!out.empty()) out.push_back('|');
        out += name;
    };
    append(static_cast<std::uint32_t>(event::Modifier::Shift), "shift");
    append(static_cast<std::uint32_t>(event::Modifier::Control), "ctrl");
    append(static_cast<std::uint32_t>(event::Modifier::Alt), "alt");
    append(static_cast<std::uint32_t>(event::Modifier::Super), "super");
    return out.empty() ? "none" : out;
}

bool parse_modifiers(std::string_view text, event::Modifier& out)
{
    out = event::Modifier::None;
    if (text == "none" || text.empty()) return true;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('|', start);
        const std::size_t stop = end == std::string_view::npos ? text.size() : end;
        const std::string_view part = text.substr(start, stop - start);
        if (part == "shift") out = out | event::Modifier::Shift;
        else if (part == "ctrl" || part == "control") out = out | event::Modifier::Control;
        else if (part == "alt") out = out | event::Modifier::Alt;
        else if (part == "super" || part == "win") out = out | event::Modifier::Super;
        else if (part == "none" && text == "none") {}
        else return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

std::string key_to_string(event::KeyCode key)
{
    using K = event::KeyCode;
    if (key >= K::A && key <= K::Z) {
        return std::string(1, static_cast<char>('a' + (static_cast<int>(key) - static_cast<int>(K::A))));
    }
    if (key >= K::Digit0 && key <= K::Digit9) {
        return std::string("digit") +
               std::to_string(static_cast<int>(key) - static_cast<int>(K::Digit0));
    }
    switch (key) {
        case K::Unknown: return "unknown";
        case K::Tab: return "tab";
        case K::Enter: return "enter";
        case K::KeypadEnter: return "keypad_enter";
        case K::Space: return "space";
        case K::Backspace: return "backspace";
        case K::Delete: return "delete";
        case K::Left: return "left";
        case K::Right: return "right";
        case K::Up: return "up";
        case K::Down: return "down";
        case K::Home: return "home";
        case K::End: return "end";
        case K::PageUp: return "page_up";
        case K::PageDown: return "page_down";
        case K::Escape: return "escape";
        case K::F1: return "f1";
        case K::F2: return "f2";
        case K::F3: return "f3";
        case K::F4: return "f4";
        case K::F5: return "f5";
        case K::F6: return "f6";
        case K::F7: return "f7";
        case K::F8: return "f8";
        case K::F9: return "f9";
        case K::F10: return "f10";
        case K::F11: return "f11";
        case K::F12: return "f12";
        case K::Minus: return "minus";
        case K::Equal: return "equal";
        case K::LeftBracket: return "left_bracket";
        case K::RightBracket: return "right_bracket";
        default: break;
    }
    return "unknown";
}

bool key_from_string(std::string_view text, event::KeyCode& out)
{
    using K = event::KeyCode;
    if (text.size() == 1) {
        const char c = text[0];
        if (c >= 'a' && c <= 'z') {
            out = static_cast<K>(static_cast<int>(K::A) + (c - 'a'));
            return true;
        }
        if (c >= 'A' && c <= 'Z') {
            out = static_cast<K>(static_cast<int>(K::A) + (c - 'A'));
            return true;
        }
        if (c >= '0' && c <= '9') {
            out = static_cast<K>(static_cast<int>(K::Digit0) + (c - '0'));
            return true;
        }
    }
    for (int i = 0; i < 10; ++i) {
        if (text == std::format("digit{}", i)) {
            out = static_cast<K>(static_cast<int>(K::Digit0) + i);
            return true;
        }
    }
    static const std::pair<std::string_view, K> kNames[] = {
        {"unknown", K::Unknown}, {"tab", K::Tab}, {"enter", K::Enter},
        {"keypad_enter", K::KeypadEnter}, {"space", K::Space},
        {"backspace", K::Backspace}, {"delete", K::Delete}, {"left", K::Left},
        {"right", K::Right}, {"up", K::Up}, {"down", K::Down}, {"home", K::Home},
        {"end", K::End}, {"page_up", K::PageUp}, {"page_down", K::PageDown},
        {"escape", K::Escape}, {"esc", K::Escape}, {"f1", K::F1}, {"f2", K::F2},
        {"f3", K::F3}, {"f4", K::F4}, {"f5", K::F5}, {"f6", K::F6}, {"f7", K::F7},
        {"f8", K::F8}, {"f9", K::F9}, {"f10", K::F10}, {"f11", K::F11}, {"f12", K::F12},
        {"minus", K::Minus}, {"equal", K::Equal}, {"left_bracket", K::LeftBracket},
        {"right_bracket", K::RightBracket},
    };
    for (const auto& [name, key] : kNames) {
        if (text == name) {
            out = key;
            return true;
        }
    }
    return false;
}

bool parse_u32(std::string_view text, std::uint32_t& out)
{
    if (text.empty() || text[0] == '-') return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(std::string(text).c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0' || value > 0xFFFFFFFFull) return false;
    out = static_cast<std::uint32_t>(value);
    return true;
}

bool parse_int(std::string_view text, int& out)
{
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const long long value = std::strtoll(std::string(text).c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0' || value < -2147483648LL ||
        value > 2147483647LL) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool parse_float(std::string_view text, float& out)
{
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const float value = std::strtof(std::string(text).c_str(), &end);
    if (errno != 0 || end == nullptr || *end != '\0' || !std::isfinite(value)) return false;
    out = value;
    return true;
}

std::vector<std::string_view> split_tokens(std::string_view line)
{
    std::vector<std::string_view> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= line.size()) break;
        std::size_t j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r' &&
               line[j] != '\n') {
            ++j;
        }
        tokens.emplace_back(line.substr(i, j - i));
        i = j;
    }
    return tokens;
}

std::string bytes_to_hex(std::string_view text)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() * 2);
    for (const unsigned char c : text) {
        out.push_back(kDigits[c >> 4]);
        out.push_back(kDigits[c & 0x0F]);
    }
    return out;
}

bool hex_to_bytes(std::string_view text, std::string& out)
{
    if ((text.size() & 1u) != 0) return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out.clear();
    out.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int hi = nibble(text[i]);
        const int lo = nibble(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<char>((hi << 4) | lo));
    }
    return true;
}

bool starts_with(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool parse_char_token(std::string_view token, char32_t& out)
{
    if (token.size() < 3) return false;
    std::string_view hex = token;
    if (starts_with(token, "U+") || starts_with(token, "u+")) hex = token.substr(2);
    else if (starts_with(token, "0x") || starts_with(token, "0X")) hex = token.substr(2);
    else return false;
    if (hex.empty() || hex.size() > 6) return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long value = std::strtoul(std::string(hex).c_str(), &end, 16);
    if (errno != 0 || end == nullptr || *end != '\0' || value > 0x10FFFFul) return false;
    out = static_cast<char32_t>(value);
    return true;
}

bool parse_key_value(std::vector<std::string_view>& tokens, std::size_t start,
                     const char* key, std::string_view& value)
{
    const std::string prefix = std::string(key) + "=";
    for (std::size_t i = start; i < tokens.size(); ++i) {
        if (starts_with(tokens[i], prefix)) {
            value = tokens[i].substr(prefix.size());
            return true;
        }
    }
    return false;
}

bool parse_input_tokens(const std::vector<std::string_view>& tokens, ScriptEvent& out,
                        std::string& error)
{
    if (tokens.size() < 2) {
        error = "missing event kind or frame";
        return false;
    }
    std::uint32_t frame = 0;
    if (!parse_u32(tokens[1], frame)) {
        error = "invalid frame number";
        return false;
    }
    out.frame = frame;
    out.event = {};
    const std::string_view kind = tokens[0];
    std::vector<std::string_view> mutable_tokens(tokens.begin(), tokens.end());
    const auto require_float = [&](std::size_t index, float& value) -> bool {
        if (index >= tokens.size() || !parse_float(tokens[index], value)) {
            error = "invalid numeric event token";
            return false;
        }
        return true;
    };
    const auto parse_mods = [&](std::size_t start) -> bool {
        std::string_view value;
        if (!parse_key_value(mutable_tokens, start, "mods", value)) return true;
        if (!parse_modifiers(value, out.event.mods)) {
            error = "invalid modifiers";
            return false;
        }
        return true;
    };

    if (kind == "mouse_move") {
        out.event.type = event::InputEvent::Type::MouseMove;
        if (!require_float(2, out.event.mouse_pos.x) ||
            !require_float(3, out.event.mouse_pos.y) || !parse_mods(4)) {
            return false;
        }
        return true;
    }
    if (kind == "mouse_down" || kind == "mouse_up") {
        out.event.type = kind == "mouse_down" ? event::InputEvent::Type::MouseButtonDown
                                              : event::InputEvent::Type::MouseButtonUp;
        if (!require_float(2, out.event.mouse_pos.x) ||
            !require_float(3, out.event.mouse_pos.y)) {
            return false;
        }
        std::string_view button;
        if (parse_key_value(mutable_tokens, 4, "button", button) &&
            !parse_int(button, out.event.mouse_button)) {
            error = "invalid mouse button";
            return false;
        }
        if (!parse_mods(4)) return false;
        return true;
    }
    if (kind == "mouse_scroll") {
        out.event.type = event::InputEvent::Type::MouseScroll;
        if (!require_float(2, out.event.mouse_pos.x) ||
            !require_float(3, out.event.mouse_pos.y)) {
            return false;
        }
        std::string_view dx;
        std::string_view dy;
        if (parse_key_value(mutable_tokens, 4, "dx", dx) && !parse_float(dx, out.event.scroll_delta_x)) {
            error = "invalid scroll delta x";
            return false;
        }
        if (parse_key_value(mutable_tokens, 4, "dy", dy) && !parse_float(dy, out.event.scroll_delta)) {
            error = "invalid scroll delta y";
            return false;
        }
        if (!parse_mods(4)) return false;
        return true;
    }
    if (kind == "key_down" || kind == "key_up") {
        out.event.type = kind == "key_down" ? event::InputEvent::Type::KeyDown
                                            : event::InputEvent::Type::KeyUp;
        std::string_view key;
        if (!parse_key_value(mutable_tokens, 2, "key", key) ||
            !key_from_string(key, out.event.key)) {
            error = "invalid key name";
            return false;
        }
        if (!parse_mods(2)) return false;
        return true;
    }
    if (kind == "char") {
        if (tokens.size() < 3) {
            error = "char event missing codepoint";
            return false;
        }
        out.event.type = event::InputEvent::Type::CharInput;
        if (!parse_char_token(tokens[2], out.event.codepoint)) {
            error = "invalid char codepoint";
            return false;
        }
        return true;
    }
    if (kind == "ime_preedit" || kind == "ime_commit") {
        out.event.type = kind == "ime_preedit" ? event::InputEvent::Type::ImePreedit
                                                : event::InputEvent::Type::ImeCommit;
        std::string_view hex;
        if (parse_key_value(mutable_tokens, 2, "hex", hex)) {
            if (!hex_to_bytes(hex, out.event.text)) {
                error = "invalid ime text hex";
                return false;
            }
        }
        return true;
    }
    error = "unknown event kind: " + std::string(kind);
    return false;
}
} // namespace

void InputScript::add(std::uint32_t frame, const event::InputEvent& input)
{
    ScriptEvent item;
    item.frame = frame;
    item.event = input;
    item.event.handled = false;
    events_.push_back(item);
}

void InputScript::add_move(std::uint32_t frame, glm::vec2 pos, event::Modifier mods)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::MouseMove;
    input.mouse_pos = pos;
    input.mods = mods;
    add(frame, input);
}

void InputScript::add_mouse_down(std::uint32_t frame, glm::vec2 pos, int button,
                                 event::Modifier mods)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::MouseButtonDown;
    input.mouse_pos = pos;
    input.mouse_button = button;
    input.mods = mods;
    add(frame, input);
}

void InputScript::add_mouse_up(std::uint32_t frame, glm::vec2 pos, int button,
                               event::Modifier mods)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::MouseButtonUp;
    input.mouse_pos = pos;
    input.mouse_button = button;
    input.mods = mods;
    add(frame, input);
}

void InputScript::add_click(std::uint32_t frame, glm::vec2 pos, int button)
{
    add_move(frame, pos);
    add_mouse_down(frame, pos, button);
    add_mouse_up(frame, pos, button);
}

void InputScript::add_scroll(std::uint32_t frame, glm::vec2 pos, float delta_x, float delta_y,
                             event::Modifier mods)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::MouseScroll;
    input.mouse_pos = pos;
    input.scroll_delta_x = delta_x;
    input.scroll_delta = delta_y;
    input.mods = mods;
    add(frame, input);
}

void InputScript::add_key(std::uint32_t frame, event::KeyCode key, bool down,
                          event::Modifier mods)
{
    event::InputEvent input;
    input.type = down ? event::InputEvent::Type::KeyDown : event::InputEvent::Type::KeyUp;
    input.key = key;
    input.mods = mods;
    add(frame, input);
}

void InputScript::add_key_down(std::uint32_t frame, event::KeyCode key, event::Modifier mods)
{
    add_key(frame, key, true, mods);
}

void InputScript::add_key_up(std::uint32_t frame, event::KeyCode key, event::Modifier mods)
{
    add_key(frame, key, false, mods);
}

void InputScript::add_char(std::uint32_t frame, char32_t codepoint)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::CharInput;
    input.codepoint = codepoint;
    add(frame, input);
}

void InputScript::add_ime_preedit(std::uint32_t frame, std::string text)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::ImePreedit;
    input.text = std::move(text);
    add(frame, input);
}

void InputScript::add_ime_commit(std::uint32_t frame, std::string text)
{
    event::InputEvent input;
    input.type = event::InputEvent::Type::ImeCommit;
    input.text = std::move(text);
    add(frame, input);
}

void InputScript::add_drag(std::uint32_t start_frame, std::uint32_t end_frame, glm::vec2 start,
                           glm::vec2 end, int button, std::uint32_t steps)
{
    if (end_frame < start_frame) std::swap(start_frame, end_frame);
    add_move(start_frame, start);
    add_mouse_down(start_frame, start, button);
    if (steps == 0) steps = std::max<std::uint32_t>(1, end_frame - start_frame);
    for (std::uint32_t i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const std::uint32_t frame =
            start_frame + static_cast<std::uint32_t>((end_frame - start_frame) * i / steps);
        add_move(frame, glm::mix(start, end, t));
    }
    add_mouse_up(end_frame, end, button);
}

void InputScript::sort_stable()
{
    std::stable_sort(events_.begin(), events_.end(),
                     [](const ScriptEvent& a, const ScriptEvent& b) { return a.frame < b.frame; });
}

std::size_t InputScript::dispatch(
    std::uint32_t frame, const std::function<void(const event::InputEvent&)>& dispatch_fn) const
{
    if (!dispatch_fn) return 0;
    std::size_t count = 0;
    for (const ScriptEvent& item : events_) {
        if (item.frame != frame) continue;
        dispatch_fn(item.event);
        ++count;
    }
    return count;
}

std::string InputScript::serialize() const
{
    std::string out(kHeader);
    out += '\n';
    for (const ScriptEvent& item : events_) {
        const event::InputEvent& e = item.event;
        const std::string mods = modifiers_to_string(e.mods);
        switch (e.type) {
            case event::InputEvent::Type::MouseMove:
                out += std::format("mouse_move {} {} {} mods={}\n", item.frame, e.mouse_pos.x,
                                   e.mouse_pos.y, mods);
                break;
            case event::InputEvent::Type::MouseButtonDown:
                out += std::format("mouse_down {} {} {} button={} mods={}\n", item.frame,
                                   e.mouse_pos.x, e.mouse_pos.y, e.mouse_button, mods);
                break;
            case event::InputEvent::Type::MouseButtonUp:
                out += std::format("mouse_up {} {} {} button={} mods={}\n", item.frame,
                                   e.mouse_pos.x, e.mouse_pos.y, e.mouse_button, mods);
                break;
            case event::InputEvent::Type::MouseScroll:
                out += std::format("mouse_scroll {} {} {} dx={} dy={} mods={}\n", item.frame,
                                   e.mouse_pos.x, e.mouse_pos.y, e.scroll_delta_x, e.scroll_delta,
                                   mods);
                break;
            case event::InputEvent::Type::KeyDown:
                out += std::format("key_down {} key={} mods={}\n", item.frame,
                                   key_to_string(e.key), mods);
                break;
            case event::InputEvent::Type::KeyUp:
                out += std::format("key_up {} key={} mods={}\n", item.frame,
                                   key_to_string(e.key), mods);
                break;
            case event::InputEvent::Type::CharInput:
                out += std::format("char {} U+{:04X}\n", item.frame,
                                   static_cast<std::uint32_t>(e.codepoint));
                break;
            case event::InputEvent::Type::ImePreedit:
                out += std::format("ime_preedit {} hex={}\n", item.frame, bytes_to_hex(e.text));
                break;
            case event::InputEvent::Type::ImeCommit:
                out += std::format("ime_commit {} hex={}\n", item.frame, bytes_to_hex(e.text));
                break;
        }
    }
    return out;
}

bool InputScript::parse(std::string_view text, std::string& error)
{
    error.clear();
    std::vector<ScriptEvent> parsed;
    std::string_view remaining = text;
    bool header_seen = false;
    int line_number = 0;
    while (!remaining.empty()) {
        const std::size_t newline = remaining.find('\n');
        const std::string_view raw_line =
            newline == std::string_view::npos ? remaining : remaining.substr(0, newline);
        remaining = newline == std::string_view::npos ? std::string_view{} : remaining.substr(newline + 1);
        ++line_number;
        std::string_view line = raw_line;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto tokens = split_tokens(line);
        if (tokens.empty()) continue;
        if (tokens[0][0] == '#') continue;
        if (!header_seen) {
            if (tokens.size() < 2 || tokens[0] != "cosine-input-script" || tokens[1] != "1") {
                error = std::format("line {}: unsupported input script header", line_number);
                return false;
            }
            header_seen = true;
            continue;
        }
        ScriptEvent item;
        std::string line_error;
        if (!parse_input_tokens(tokens, item, line_error)) {
            error = std::format("line {}: {}", line_number, line_error);
            return false;
        }
        parsed.push_back(item);
    }
    if (!header_seen) {
        error = "missing input script header";
        return false;
    }
    events_ = std::move(parsed);
    return true;
}

bool InputScript::save_file(const std::string& path, std::string& error) const
{
    error.clear();
    const std::filesystem::path target(path);
    if (target.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            error = "cannot create input script directory: " + ec.message();
            return false;
        }
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open input script for writing: " + path;
        return false;
    }
    const std::string text = serialize();
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file.good()) {
        file.close();
        std::error_code ec;
        std::filesystem::remove(path, ec);
        error = "input script write failed: " + path;
        return false;
    }
    file.close();
    return true;
}

bool InputScript::load_file(const std::string& path, std::string& error)
{
    error.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open input script: " + path;
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (!file.good() && !file.eof()) {
        error = "cannot read input script: " + path;
        return false;
    }
    return parse(text, error);
}

InputScriptRecorder::InputScriptRecorder(std::uint32_t start_frame) : frame_(start_frame) {}

void InputScriptRecorder::record(const event::InputEvent& input)
{
    script_.add(frame_, input);
}

void InputScriptRecorder::clear()
{
    script_.clear();
}
} // namespace xel::exporting
