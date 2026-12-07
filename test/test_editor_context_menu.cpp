// 右键菜单内容组装：ActionMap → MenuItem（label / shortcut / enabled）
//
// 只编译 action.cpp 与 menu_item.hpp 不依赖 UI 树与后端
#include "cosine/app/action.hpp"
#include "cosine/app/context_menu_builder.hpp"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

int main()
{
    using namespace xel;
    using editor::ActionMap;
    using editor::ContextMenuBuilder;

    ActionMap actions;
    int enabled_runs = 0;
    int disabled_runs = 0;
    bool allow = false;

    actions.add(editor::Action{
        "node.delete", "Delete", "Delete", [&allow] { return allow; }, [&] { ++enabled_runs; }});
    actions.add(editor::Action{
        "node.rename", "Rename...", "F2", [] { return false; }, [&] { ++disabled_runs; }});

    // 逐项从 Action 取 label / shortcut / enabled
    {
        ContextMenuBuilder builder(actions);
        builder.action("node.delete");
        builder.separator();
        builder.action("node.rename");
        const std::vector<ui::MenuItem> items = builder.take();

        assert(items.size() == 3);
        assert(items[0].label == "Delete");
        assert(items[0].shortcut == "Delete");
        assert(!items[0].enabled); // enabled 谓词此时返回 false → 置灰
        assert(items[1].separator);
        assert(items[2].label == "Rename...");
        assert(!items[2].enabled); // enabled 谓词恒 false → 置灰
    }

    // enabled 谓词为真时可用：谓词必须每次取（而不是装配时固化）
    allow = true;
    {
        ContextMenuBuilder builder(actions);
        builder.action("node.delete");
        const auto items = builder.take();
        assert(items.size() == 1);
        assert(items[0].enabled);
    }

    // 未知 id 退化成禁用项 不静默丢弃（否则菜单里凭空少一行会误点相邻项）
    {
        ContextMenuBuilder builder(actions);
        builder.action("nope");
        const auto items = builder.take();
        assert(items.size() == 1);
        assert(!items[0].enabled);
        assert(items[0].label == "nope");
    }

    // 子菜单与自定义项
    {
        ContextMenuBuilder builder(actions);
        builder.submenu("More", {ui::MenuItem::make("Nested", [] {})});
        builder.raw(ui::MenuItem::make("Custom", [&] { ++enabled_runs; }, "X"));
        const auto items = builder.take();
        assert(items.size() == 2);
        assert(items[0].has_submenu());
        assert(items[0].children.size() == 1);
        assert(items[1].label == "Custom");
        items[1].action();
        assert(enabled_runs == 1);
    }

    // take() 清空：同一 builder 可以复用
    {
        ContextMenuBuilder builder(actions);
        builder.action("node.delete");
        assert(!builder.empty());
        builder.take();
        assert(builder.empty());
    }

    std::printf("test_editor_context_menu: all passed\n");
    return 0;
}
