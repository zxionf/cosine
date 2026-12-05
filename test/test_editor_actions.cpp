// 编辑器动作层：快捷键解析与派发。
//
// 只编译 action.cpp，不依赖 UI/后端。
#include "cosine/app/action.hpp"

#include <cassert>
#include <cstdio>

int main()
{
    using namespace xel;
    using editor::Action;
    using editor::ActionMap;
    using editor::Shortcut;

    // 解析：修饰键 + 主键，大小写/别名都接受。
    {
        const Shortcut shortcut = Shortcut::parse("Ctrl+Shift+S");
        assert(shortcut.valid());
        assert(shortcut.key == event::KeyCode::S);
        assert(event::has_modifier(shortcut.mods, event::Modifier::Control));
        assert(event::has_modifier(shortcut.mods, event::Modifier::Shift));
        assert(!event::has_modifier(shortcut.mods, event::Modifier::Alt));
    }
    assert(Shortcut::parse("space").key == event::KeyCode::Space);
    assert(Shortcut::parse("Delete").key == event::KeyCode::Delete);
    assert(Shortcut::parse("del").key == event::KeyCode::Delete);
    assert(Shortcut::parse("F2").key == event::KeyCode::F2);
    assert(Shortcut::parse("ctrl+z").mods == event::Modifier::Control);
    assert(!Shortcut::parse("").valid());
    assert(!Shortcut::parse("Ctrl+Nope").valid());

    // 派发：匹配才执行；禁用的动作既不执行也不吞事件。
    int runs = 0;
    int disabled_runs = 0;
    ActionMap actions;
    actions.add(Action{"file.save", "Save", "Ctrl+S", {}, [&] { ++runs; }});
    actions.add(Action{"edit.delete", "Delete", "Delete", [] { return false; },
                       [&] { ++disabled_runs; }});

    event::InputEvent key;
    key.type = event::InputEvent::Type::KeyDown;

    key.key = event::KeyCode::S;
    key.mods = event::Modifier::Control;
    assert(actions.dispatch(key));
    assert(runs == 1);

    // 修饰键不全：不匹配。
    key.mods = event::Modifier::None;
    assert(!actions.dispatch(key));
    assert(runs == 1);

    // 键位不同：不匹配。
    key.key = event::KeyCode::D;
    assert(!actions.dispatch(key));

    // 禁用的动作：不执行，也不消费。
    key.key = event::KeyCode::Delete;
    assert(!actions.dispatch(key));
    assert(disabled_runs == 0);

    // 菜单/工具栏按 id 查找。
    assert(actions.find("file.save") != nullptr);
    assert(actions.find("missing") == nullptr);
    assert(actions.run("file.save"));
    assert(runs == 2);

    std::printf("test_editor_actions: all passed\n");
    return 0;
}
