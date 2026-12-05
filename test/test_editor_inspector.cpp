// 属性检查器：分组按节点类型显隐、空选中给引导、字段随选中刷新。
//
// 只编译 inspector_panel.cpp + document.cpp + cosine_ui/model；不需要窗口。
#include "cosine/document/document.hpp"
#include "cosine/panels/inspector_panel.hpp"

#include "ui/node.hpp"
#include "ui/widgets/primitives/label.hpp"

#include <cassert>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

namespace
{
xel::scene::NodeId find_named(const xel::scene::Scene& scene, std::string_view name)
{
    for (const auto& [id, node] : scene.nodes()) {
        if (node.name == name) return id;
    }
    return xel::scene::kInvalidNode;
}

const xel::ui::Node* find_section(const xel::ui::Node& root, std::string_view title)
{
    if (root.semantics_label() == title) return &root;
    for (const auto& child : root.children()) {
        if (const auto* found = find_section(*child, title)) return found;
    }
    return nullptr;
}

const xel::ui::Label* find_label_containing(const xel::ui::Node& root, std::string_view text)
{
    if (const auto* label = dynamic_cast<const xel::ui::Label*>(&root)) {
        if (label->text().find(text) != std::string::npos) return label;
    }
    for (const auto& child : root.children()) {
        if (const auto* found = find_label_containing(*child, text)) return found;
    }
    return nullptr;
}
} // namespace

int main()
{
    using namespace xel;

    editor::Document document;
    editor::InspectorPanel inspector(document, [] {}, [](std::string) {});
    std::unique_ptr<ui::Node> widget = inspector.take_widget();
    assert(widget != nullptr);

    const auto card = find_named(document.scene(), "Card");
    const auto title = find_named(document.scene(), "Title");
    assert(card != xel::scene::kInvalidNode);
    assert(title != xel::scene::kInvalidNode);

    const ui::Node* shape_section = find_section(*widget, "Shape");
    const ui::Node* text_section = find_section(*widget, "Text");
    const ui::Node* node_section = find_section(*widget, "Node");
    const ui::Label* hint = find_label_containing(*widget, "Select a node");
    assert(shape_section != nullptr && text_section != nullptr && node_section != nullptr);
    assert(hint != nullptr);

    // 默认选中演示卡片（Shape）：Shape 分组可见，Text 不可见，引导文字隐藏。
    assert(shape_section->visible());
    assert(!text_section->visible());
    assert(!hint->visible());

    // 切到 Text：分组跟着选中走。
    document.select(title);
    assert(!shape_section->visible());
    assert(text_section->visible());
    assert(!hint->visible());

    // 空选中：所有分组隐藏，引导文字可见。
    document.select(xel::scene::kInvalidNode);
    assert(!shape_section->visible());
    assert(!text_section->visible());
    assert(!node_section->visible());
    assert(hint->visible());

    std::printf("test_editor_inspector: all passed\n");
    return 0;
}
