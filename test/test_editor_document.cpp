// 编者文档的契约测试：唯一真值、命令栈、通知与路径。
//
// 只编译 document.cpp + cosine_model，不引入 UI/后端。
#include "cosine/document/document.hpp"

#include "model/command.hpp"

#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>

int main()
{
    using namespace xel;
    using editor::Document;

    Document doc;

    // 演示项目：默认选中卡片，路径 root → Stage → Card。
    assert(doc.demo_card() != scene::kInvalidNode);
    assert(doc.selected() == doc.demo_card());
    assert(doc.scene().root() != scene::kInvalidNode);
    assert((doc.path_of(doc.demo_card()) == std::vector<int>{0, 0, 0}));
    assert(!doc.dirty());

    // 通知分流：选中只进 selection；结构变化同时进 structure 与 model。
    int model_hits = 0;
    int structure_hits = 0;
    int selection_hits = 0;
    doc.on_model_changed([&] { ++model_hits; });
    doc.on_structure_changed([&] { ++structure_hits; });
    doc.on_selection_changed([&] { ++selection_hits; });

    const auto box = doc.scene().create(scene::NodeType::Shape, "Box");
    doc.select(box);
    assert(selection_hits == 1);
    assert(model_hits == 0);
    assert(!doc.dirty());

    doc.touch_structure();
    assert(structure_hits == 1);
    assert(model_hits == 1);
    assert(doc.dirty());

    // 命令统一经 push 入栈：apply 立即生效，undo/redo 往返一致。
    const auto card = doc.demo_card();
    auto writer = [](scene::Node& node, float value) { node.transform.position.x = value; };
    const float before = doc.scene().find(card)->transform.position.x;
    doc.push(std::make_unique<model::SetNodeFieldCommand>(card, "Pos X", writer, before,
                                                          300.0f));
    assert(doc.scene().find(card)->transform.position.x == 300.0f);
    assert(doc.can_undo());

    assert(doc.undo());
    assert(doc.scene().find(card)->transform.position.x == before);
    assert(!doc.can_undo());
    assert(doc.can_redo());

    assert(doc.redo());
    assert(doc.scene().find(card)->transform.position.x == 300.0f);

    // 无效节点没有路径。
    assert(doc.path_of(scene::kInvalidNode).empty());

    // 画布尺寸：变才通知，默认 1280×720，reset/adopt 后回到默认。
    assert((doc.canvas_size() == glm::vec2{1280.0f, 720.0f}));
    int canvas_hits = 0;
    doc.on_model_changed([&] { ++canvas_hits; });
    doc.set_canvas_size({800.0f, 600.0f});
    assert((doc.canvas_size() == glm::vec2{800.0f, 600.0f}));
    assert(canvas_hits == 1);
    assert(doc.dirty());
    doc.set_canvas_size({800.0f, 600.0f});
    assert(canvas_hits == 1);

    // 载入替换：清栈、清选中、清 demo、标记已保存。
    model::Project empty;
    doc.adopt(std::move(empty), "some/demo.cos");
    assert(doc.path() == "some/demo.cos");
    assert(doc.selected() == scene::kInvalidNode);
    assert(doc.demo_card() == scene::kInvalidNode);
    assert(!doc.dirty());
    assert(!doc.can_undo());
    assert(doc.scene().root() != scene::kInvalidNode);
    assert(doc.scene().size() == 1);
    assert((doc.canvas_size() == glm::vec2{1280.0f, 720.0f}));

    // 新建：路径与脏标记清零。
    doc.reset();
    assert(doc.path().empty());
    assert(doc.selected() == scene::kInvalidNode);
    assert(!doc.dirty());

    std::printf("test_editor_document: all passed\n");
    return 0;
}
