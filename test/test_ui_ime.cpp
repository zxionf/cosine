// 阶段 5.4（IME 部分）：平台 IME 事件路由 / TextInput preedit/commit / host 回调
#include "ui/input/cursor.hpp"
#include "ui/system/ui_runtime.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include "events/event.hpp"

#include <cassert>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace xel;

struct HostProbe
{
    std::vector<bool> active;
    std::vector<std::pair<glm::vec2, glm::vec2>> areas;

    ui::UiRuntime::Hooks hooks()
    {
        return {
            [](ui::CursorShape) {},
            [](float) {},
            [this](bool value) { active.push_back(value); },
            [this](glm::vec2 pos, glm::vec2 size) { areas.emplace_back(pos, size); },
        };
    }

    bool last_active() const { return !active.empty() && active.back(); }
};

event::InputEvent preedit(std::string text)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::ImePreedit;
    event.text = std::move(text);
    return event;
}

event::InputEvent commit(std::string text)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::ImeCommit;
    event.text = std::move(text);
    return event;
}

void test_preedit_commit_and_cursor_area()
{
    ui::UiRuntime runtime;
    HostProbe host;
    runtime.bind_host(host.hooks());
    runtime.set_viewport({400.0f, 200.0f});
    runtime.tick();

    auto input = std::make_unique<ui::TextInput>("ab", 200.0f);
    ui::TextInput* raw = input.get();
    raw->set_pos(20.0f, 20.0f);
    raw->set_size(200.0f, 32.0f);
    std::vector<std::string> changes;
    raw->set_on_change([&](const std::string& value) { changes.push_back(value); });
    runtime.root().add(std::move(input));
    runtime.tick();

    runtime.set_focus(raw);
    assert(host.last_active());
    assert(!host.areas.empty());
    const std::size_t area_count = host.areas.size();

    // preedit 只显示组合内容 不改 text；候选区随光标更新
    runtime.dispatch(preedit("ni"));
    assert(raw->composing());
    assert(raw->preedit() == "ni");
    assert(raw->text() == "ab");
    assert(host.areas.size() > area_count);

    runtime.dispatch(preedit("你"));
    assert(raw->preedit() == "你");
    assert(raw->text() == "ab");

    // commit 插入最终文本 并清空 preedit 触发一次 on_change
    runtime.dispatch(commit("你好"));
    assert(!raw->composing());
    assert(raw->preedit().empty());
    assert(raw->text() == "ab你好");
    assert(changes.size() == 1 && changes.back() == "ab你好");

    // 选区被 commit 取代
    raw->set_text("ab");
    raw->on_key_down(event::KeyCode::A, event::Modifier::Control);
    runtime.dispatch(preedit("zhong"));
    runtime.dispatch(commit("中文"));
    assert(raw->text() == "中文");
    assert(!raw->composing());

    // 空 preedit 取消组合 不改文本
    runtime.dispatch(preedit("pin"));
    assert(raw->composing());
    runtime.dispatch(preedit(""));
    assert(!raw->composing());
    assert(raw->text() == "中文");
}

void test_cancel_focus_and_disabled()
{
    ui::UiRuntime runtime;
    HostProbe host;
    runtime.bind_host(host.hooks());
    runtime.set_viewport({400.0f, 200.0f});
    runtime.tick();

    auto input = std::make_unique<ui::TextInput>("base", 200.0f);
    ui::TextInput* raw = input.get();
    raw->set_pos(10.0f, 10.0f);
    raw->set_size(180.0f, 30.0f);
    runtime.root().add(std::move(input));
    runtime.tick();
    runtime.set_focus(raw);
    assert(host.last_active());

    // Escape 取消当前 preedit（合成事件兜底）
    runtime.dispatch(preedit("ni"));
    assert(raw->composing());
    event::InputEvent escape;
    escape.type = event::InputEvent::Type::KeyDown;
    escape.key = event::KeyCode::Escape;
    runtime.dispatch(escape);
    assert(!raw->composing());
    assert(raw->text() == "base");

    // 合成事件 Backspace 退回一个组合字符 不改 committed 文本
    runtime.dispatch(preedit("nihao"));
    assert(raw->composing());
    event::InputEvent backspace;
    backspace.type = event::InputEvent::Type::KeyDown;
    backspace.key = event::KeyCode::Backspace;
    runtime.dispatch(backspace);
    assert(raw->preedit() == "niha");
    assert(raw->text() == "base");

    // 失焦清空 preedit 并关闭 IME
    runtime.dispatch(preedit("hao"));
    assert(raw->composing());
    runtime.set_focus(nullptr);
    assert(!raw->composing());
    assert(!host.last_active());

    // 禁用控件不接受 preedit/commit
    raw->set_enabled(false);
    runtime.set_focus(raw);
    assert(!host.last_active());
    runtime.dispatch(preedit("x"));
    runtime.dispatch(commit("X"));
    assert(!raw->composing());
    assert(raw->text() == "base");

    raw->set_enabled(true);
    runtime.set_focus(nullptr);
    runtime.set_focus(raw);
    assert(host.last_active());
    runtime.dispatch(commit("!"));
    assert(raw->text() == "base!");
}

void test_ime_routed_only_to_focus()
{
    ui::UiRuntime runtime;
    runtime.set_viewport({300.0f, 200.0f});
    runtime.tick();

    auto input = std::make_unique<ui::TextInput>("x", 150.0f);
    ui::TextInput* raw = input.get();
    raw->set_size(150.0f, 30.0f);
    runtime.root().add(std::move(input));
    runtime.tick();

    runtime.dispatch(preedit("ni"));
    runtime.dispatch(commit("你"));
    assert(raw->preedit().empty());
    assert(raw->text() == "x");
}
} // namespace

int main()
{
    test_preedit_commit_and_cursor_area();
    test_cancel_focus_and_disabled();
    test_ime_routed_only_to_focus();
    std::printf("test_ui_ime: all passed\n");
    return 0;
}
