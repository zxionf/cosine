// 阶段 3：帧号驱动输入脚本 / 录制 / 重放逻辑测试
#include "export/input_script.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_runtime.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

namespace
{
using namespace xel;
using namespace xel::exporting;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

bool near(float a, float b, float epsilon = 1e-4f)
{
    return std::fabs(a - b) <= epsilon;
}

void test_script_dispatch_to_ui()
{
    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 800.0f, 600.0f);
    auto button_owner = std::make_unique<ui::Button>("OK");
    auto* button = button_owner.get();
    button->set_geometry({{10.0f, 10.0f}, {100.0f, 40.0f}});
    int clicks = 0;
    button->set_on_click([&clicks] { ++clicks; });
    root->add(std::move(button_owner));

    auto slider_owner = std::make_unique<ui::Slider>(200.0f);
    auto* slider = slider_owner.get();
    slider->set_geometry({{10.0f, 100.0f}, {200.0f, 40.0f}});
    slider->set_range(0.0f, 100.0f);
    slider->set_step(0.0f);
    float slider_value = -1.0f;
    slider->set_on_change([&slider_value](float value) { slider_value = value; });
    root->add(std::move(slider_owner));

    auto input_owner = std::make_unique<ui::TextInput>("", 220.0f);
    auto* input = input_owner.get();
    input->set_geometry({{10.0f, 200.0f}, {220.0f, 40.0f}});
    root->add(std::move(input_owner));

    ui::UiRuntime runtime{std::move(root)};
    InputScript script;
    script.add_move(0, {60.0f, 30.0f});
    script.add_click(1, {60.0f, 30.0f});
    script.add_drag(2, 6, {150.0f, 120.0f}, {30.0f, 120.0f}, 0, 4);
    script.add_click(7, {30.0f, 210.0f});
    script.add_char(8, U'A');
    script.add_char(9, U'B');
    script.add_key_down(10, event::KeyCode::Backspace);
    script.add_key_up(11, event::KeyCode::Backspace);
    script.add_char(12, U'C');
    script.add_ime_preedit(13, "ni");
    script.add_ime_commit(13, "你");

    bool hovered_ok = false;
    for (std::uint32_t frame = 0; frame <= 13; ++frame) {
        script.dispatch(frame, [&](const event::InputEvent& input_event) {
            runtime.dispatch(input_event);
        });
        if (frame == 0) hovered_ok = button->is_hovered();
    }
    check(hovered_ok, "hover event injected by frame");
    check(clicks == 1, "click injected by frame");
    check(slider_value > 5.0f && slider_value < 95.0f, "drag moves slider value");
    check(slider->value() == slider_value, "slider callback updates value");
    check(input->text() == "AC你", "key, char and ime events edit text input");
    check(runtime.uisys().focused() == input, "click shifts focus to text input");
}

void test_script_serialization()
{
    InputScript script;
    script.add_move(0, {12.5f, 33.25f});
    script.add_click(1, {60.0f, 30.0f}, 0);
    script.add_mouse_down(2, {1.0f, 2.0f}, 1, event::Modifier::Shift | event::Modifier::Control);
    script.add_mouse_up(3, {1.0f, 2.0f}, 1, event::Modifier::Shift | event::Modifier::Control);
    script.add_scroll(4, {20.0f, 30.0f}, -1.5f, 2.25f, event::Modifier::Alt);
    script.add_key_down(5, event::KeyCode::Tab);
    script.add_key_up(5, event::KeyCode::Tab);
    script.add_key_down(6, event::KeyCode::F9, event::Modifier::Super);
    script.add_key_up(7, event::KeyCode::F9, event::Modifier::Super);
    script.add_char(8, U'X');
    script.add_ime_preedit(9, "ni");
    script.add_ime_commit(9, "你好");
    script.add_drag(10, 14, {10.0f, 20.0f}, {110.0f, 60.0f}, 0, 4);
    script.sort_stable();

    const std::string text = script.serialize();
    check(text.find("cosine-input-script 1") != std::string::npos,
          "serialized script header");
    check(text.find("mouse_move 0") != std::string::npos, "serialized mouse move");
    check(text.find("key_down 5 key=tab") != std::string::npos, "serialized key name");
    check(text.find("char 8 U+0058") != std::string::npos, "serialized char codepoint");
    check(text.find("mods=shift|ctrl") != std::string::npos, "serialized modifiers");
    check(text.find("ime_preedit 9 hex=") != std::string::npos, "serialized ime preedit");
    check(text.find("ime_commit 9 hex=") != std::string::npos, "serialized ime commit");

    InputScript parsed;
    std::string error;
    check(parsed.parse(text, error), "script roundtrip parse");
    check(parsed.size() == script.size(), "script roundtrip event count");
    bool same = parsed.size() == script.size();
    for (std::size_t i = 0; same && i < script.size(); ++i) {
        const ScriptEvent& a = script.events()[i];
        const ScriptEvent& b = parsed.events()[i];
        if (a.frame != b.frame || a.event.type != b.event.type ||
            a.event.mouse_button != b.event.mouse_button || a.event.key != b.event.key ||
            a.event.mods != b.event.mods || a.event.codepoint != b.event.codepoint ||
            a.event.text != b.event.text ||
            !near(a.event.mouse_pos.x, b.event.mouse_pos.x) ||
            !near(a.event.mouse_pos.y, b.event.mouse_pos.y) ||
            !near(a.event.scroll_delta_x, b.event.scroll_delta_x) ||
            !near(a.event.scroll_delta, b.event.scroll_delta)) {
            same = false;
        }
    }
    check(same, "script roundtrip preserves events");

    check(!parsed.parse("bad-header\n", error) && !error.empty(),
          "reject unsupported header");
    check(!parsed.parse("cosine-input-script 1\nmouse_move 0 bad 10\n", error) &&
              !error.empty(),
          "reject invalid mouse move token");
    check(!parsed.parse("cosine-input-script 1\nkey_down 0 key=not_a_key\n", error) &&
              !error.empty(),
          "reject unknown key name");

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_input_script_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto path = (dir / "input.iin").string();
    check(script.save_file(path + ".tmp", error), "save script file");
    // save to actual path then load
    check(script.save_file(path, error), "save script main file");
    InputScript loaded;
    check(loaded.load_file(path, error), "load script file");
    check(loaded.size() == script.size(), "loaded script event count");
    InputScript missing;
    check(!missing.load_file((dir / "missing.iin").string(), error) && !error.empty(),
          "missing script file error");
    std::filesystem::remove_all(dir, ec);

    InputScriptRecorder recorder(5);
    event::InputEvent key;
    key.type = event::InputEvent::Type::KeyDown;
    key.key = event::KeyCode::Enter;
    recorder.record(key);
    recorder.set_frame(7);
    event::InputEvent move;
    move.type = event::InputEvent::Type::MouseMove;
    move.mouse_pos = {4.0f, 5.0f};
    recorder.record(move);
    check(recorder.size() == 2 && recorder.script().events()[0].frame == 5 &&
              recorder.script().events()[1].frame == 7,
          "input recorder attaches frame index");
    recorder.clear();
    check(recorder.size() == 0, "input recorder clear");
}
} // namespace

int main()
{
    test_script_dispatch_to_ui();
    test_script_serialization();
    if (g_failures != 0) {
        std::fprintf(stderr, "input script tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("input script tests passed\n");
    return 0;
}
