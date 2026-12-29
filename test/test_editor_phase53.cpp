// 阶段 5.3：编辑事务边界 / 动画求值与属性面板显示统一（D08）
#include "cosine/document/document.hpp"
#include "cosine/panels/inspector_panel.hpp"

#include "model/command.hpp"
#include "model/evaluation.hpp"
#include "model/property.hpp"
#include "ui/node.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/drag_float.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>

namespace
{
using namespace xel;

bool nearly(float a, float b, float eps = 1.0e-4f)
{
    return std::fabs(a - b) <= eps;
}

scene::NodeId find_named(const scene::Scene& scene, std::string_view name)
{
    for (const auto& [id, node] : scene.nodes()) {
        if (node.name == name) return id;
    }
    return scene::kInvalidNode;
}

template <typename T>
T* find_widget(ui::Node& root, std::string_view label)
{
    if (auto* widget = dynamic_cast<T*>(&root)) {
        if (widget->semantics_label() == label) return widget;
    }
    for (const auto& child : root.children()) {
        if (auto* found = find_widget<T>(*child, label)) return found;
    }
    return nullptr;
}

// 拖动一个 DragFloat 一像素（默认步长按 200 像素走完全程）
void drag_one_pixel(ui::DragFloat& widget)
{
    assert(widget.on_mouse_down({100.0f, 100.0f}, 0));
    assert(widget.on_mouse_move({101.0f, 100.0f}));
    assert(widget.on_mouse_up({101.0f, 100.0f}, 0));
}

void test_transaction_multi_command_and_rollback()
{
    using namespace xel::model;
    editor::Document doc;
    const scene::NodeId title = find_named(doc.scene(), "Title");
    assert(title != scene::kInvalidNode);

    int model_hits = 0;
    int structure_hits = 0;
    doc.on_model_changed([&] { ++model_hits; });
    doc.on_structure_changed([&] { ++structure_hits; });

    auto transaction = doc.begin_transaction("two properties");
    assert(transaction.active());
    assert(!doc.begin_transaction("nested").active());

    // 事务内多次 push 只算一条撤销；提交前不发通知
    doc.push(std::make_unique<SetPropertyValueCommand>(
        title, prop::Position, PropertyValue{glm::vec2{120.0f, 70.0f}},
        PropertyValue{glm::vec2{200.0f, 80.0f}}));
    doc.push(std::make_unique<SetPropertyValueCommand>(
        title, prop::Scale, PropertyValue{glm::vec2{1.0f, 1.0f}},
        PropertyValue{glm::vec2{2.0f, 3.0f}}));
    assert(model_hits == 0);
    assert(structure_hits == 0);
    assert(doc.can_undo() == false);

    assert(transaction.commit());
    assert(!transaction.active());
    assert(model_hits == 1);
    assert(structure_hits == 0);
    assert(doc.stack().undo_count() == 1);
    const auto* node = doc.scene().find(title);
    assert(node != nullptr);
    assert(nearly(node->transform.position.x, 200.0f));
    assert(nearly(node->transform.scale.y, 3.0f));

    // 一次 undo 全部回滚
    assert(doc.undo());
    node = doc.scene().find(title);
    assert(nearly(node->transform.position.x, 120.0f));
    assert(nearly(node->transform.scale.y, 1.0f));
    assert(doc.redo());
    assert(nearly(doc.scene().find(title)->transform.position.x, 200.0f));

    // 直接改模型 + 快照兜底 + rollback 不污染撤销栈/脏标记
    editor::Document fresh;
    const scene::NodeId card = fresh.demo_card();
    assert(!fresh.dirty());
    auto rollback_tx = fresh.begin_transaction("live preview");
    fresh.preview_property(card, prop::Rotation, PropertyValue{1.0f}, fresh.player().time());
    assert(nearly(fresh.scene().find(card)->transform.rotation, 1.0f));
    rollback_tx.rollback();
    assert(nearly(fresh.scene().find(card)->transform.rotation, 0.0f));
    assert(!fresh.dirty());
    assert(!fresh.can_undo());

    // 快照提交：结构化修改触发一次 structure 通知 可撤销
    int snap_structure = 0;
    fresh.on_structure_changed([&] { ++snap_structure; });
    auto snapshot_tx = fresh.begin_transaction("rename snapshot");
    fresh.scene().find(card)->name = "RenamedBySnapshot";
    assert(snap_structure == 0);
    assert(snapshot_tx.commit());
    assert(snap_structure == 1);
    assert(fresh.scene().find(card)->name == "RenamedBySnapshot");
    assert(fresh.undo());
    assert(fresh.scene().find(card)->name == "Card");
    assert(snap_structure == 2);
    assert(fresh.redo());
    assert(fresh.scene().find(card)->name == "RenamedBySnapshot");

    // 事务内结构命令：提交前无通知 提交/撤销各一次 structure
    editor::Document structural;
    int structural_hits = 0;
    structural.on_structure_changed([&] { ++structural_hits; });
    auto add_tx = structural.begin_transaction("add node");
    scene::Node added;
    added.type = scene::NodeType::Shape;
    added.name = "Added";
    structural.push(std::make_unique<AddNodeCommand>(added));
    assert(structural_hits == 0);
    assert(add_tx.commit());
    assert(structural_hits == 1);
    assert(find_named(structural.scene(), "Added") != scene::kInvalidNode);
    assert(structural.undo());
    assert(structural_hits == 2);
    assert(find_named(structural.scene(), "Added") == scene::kInvalidNode);
    assert(structural.redo());
    assert(structural_hits == 3);
}

void test_evaluation_is_unified_and_non_mutating()
{
    using namespace xel::model;
    editor::Document doc;
    const scene::NodeId card = doc.demo_card();
    const scene::NodeId title = find_named(doc.scene(), "Title");
    assert(card != scene::kInvalidNode && title != scene::kInvalidNode);

    // 基础场景保持作者值 派生场景按当前时间求值
    const glm::vec2 base_card = doc.scene().find(card)->transform.position;
    assert(nearly(base_card.x, 120.0f) && nearly(base_card.y, 150.0f));

    doc.seek(1.0f);
    const auto track = doc.timeline().find_track(card, prop::Position);
    assert(track != nullptr);
    const glm::vec2 expected = std::get<glm::vec2>(track->sample(1.0f));
    const auto evaluated = doc.evaluated_property(card, prop::Position);
    assert(evaluated.has_value());
    const glm::vec2 evaluated_pos = std::get<glm::vec2>(*evaluated);
    assert(nearly(evaluated_pos.x, expected.x) && nearly(evaluated_pos.y, expected.y));
    assert(nearly(doc.evaluated_scene().find(card)->transform.position.x, expected.x));

    // 播放/seek 不改基础字段
    assert(nearly(doc.scene().find(card)->transform.position.x, 120.0f));

    // 模型级 evaluation 与文档面板使用同一逻辑
    const auto model_value =
        model::evaluate_property(doc.scene(), doc.timeline(), card, prop::Position, 1.0f);
    assert(model_value.has_value());
    assert(nearly(std::get<glm::vec2>(*model_value).x, evaluated_pos.x));
    const scene::Scene evaluated_scene =
        model::evaluate_scene(doc.scene(), doc.timeline(), 1.0f);
    assert(nearly(evaluated_scene.find(card)->transform.position.x, evaluated_pos.x));
    assert(nearly(doc.scene().find(card)->transform.position.x, 120.0f));

    // 非动画属性直接取基础值
    const auto title_pos = doc.evaluated_property(title, prop::Position);
    assert(title_pos.has_value());
    assert(nearly(std::get<glm::vec2>(*title_pos).x, 120.0f));
    assert(!doc.property_animated(title, prop::Position));
    assert(doc.property_animated(card, prop::Position));
}

void test_inspector_shows_evaluated_and_auto_keys()
{
    using namespace xel::model;
    editor::Document doc;
    editor::InspectorPanel inspector(doc, [] {}, [](std::string) {});
    std::unique_ptr<ui::Node> widget = inspector.take_widget();
    assert(widget != nullptr);

    const scene::NodeId card = doc.demo_card();
    const scene::NodeId title = find_named(doc.scene(), "Title");
    auto* pos_x = find_widget<ui::DragFloat>(*widget, "Pos X");
    assert(pos_x != nullptr);

    // 时间变化后属性面板同步显示动画求值结果（而基础值仍保持 120）
    doc.seek(1.0f);
    const glm::vec2 expected = std::get<glm::vec2>(
        *model::evaluate_property(doc.scene(), doc.timeline(), card, prop::Position, 1.0f));
    assert(nearly(pos_x->value(), expected.x));
    assert(nearly(doc.scene().find(card)->transform.position.x, 120.0f));

    // 修改已动画属性：在当前时间自动打关键帧 并作为一条事务命令可撤销
    drag_one_pixel(*pos_x);
    assert(doc.can_undo());
    assert(doc.stack().undo_count() == 1);
    const Track* track = doc.timeline().find_track(card, prop::Position);
    assert(track != nullptr);
    const Keyframe* key_at_one = track->find_key(1.0f);
    assert(key_at_one != nullptr);
    const glm::vec2 after_key = std::get<glm::vec2>(key_at_one->value);
    assert(nearly(after_key.x, expected.x + 40.0f));
    // 基础字段没有被动画/面板编辑覆盖
    assert(nearly(doc.scene().find(card)->transform.position.x, 120.0f));
    assert(nearly(doc.evaluated_scene().find(card)->transform.position.x, expected.x + 40.0f));

    assert(doc.undo());
    assert(doc.timeline().find_track(card, prop::Position)->find_key(1.0f) == nullptr);
    assert(nearly(std::get<glm::vec2>(*doc.evaluated_property(card, prop::Position)).x,
                  expected.x));
    assert(doc.redo());
    assert(nearly(std::get<glm::vec2>(doc.timeline().find_track(card, prop::Position)
                                         ->find_key(1.0f)->value)
                      .x,
                  expected.x + 40.0f));

    // 修改非动画属性：直接写基础字段 走 SetPropertyValueCommand 一条撤销
    doc.select(title);
    assert(nearly(pos_x->value(), 120.0f));
    drag_one_pixel(*pos_x);
    assert(doc.stack().undo_count() == 2);
    assert(nearly(doc.scene().find(title)->transform.position.x, 160.0f));
    assert(nearly(doc.evaluated_scene().find(title)->transform.position.x, 160.0f));
    assert(doc.undo());
    assert(nearly(doc.scene().find(title)->transform.position.x, 120.0f));
    assert(doc.redo());
    assert(nearly(doc.scene().find(title)->transform.position.x, 160.0f));
}

void test_visible_checkbox_auto_key()
{
    using namespace xel::model;
    editor::Document doc;
    const scene::NodeId card = doc.demo_card();
    // 给 Visible 建一条现有轨道 让属性进入动画态
    auto& track = doc.timeline().add_track(card, prop::Visible);
    track.add_key({0.0f, PropertyValue{true}, Easing::Linear});
    track.add_key({2.0f, PropertyValue{true}, Easing::Linear});
    doc.seek(1.0f);

    editor::InspectorPanel inspector(doc, [] {}, [](std::string) {});
    std::unique_ptr<ui::Node> widget = inspector.take_widget();
    auto* visible = find_widget<ui::Checkbox>(*widget, "Visible");
    assert(visible != nullptr);
    assert(visible->checked());

    assert(visible->on_click({0.0f, 0.0f}, 0));
    assert(doc.can_undo());
    const auto value = doc.evaluated_property(card, prop::Visible);
    assert(value.has_value() && !std::get<bool>(*value));
    assert(doc.undo());
    assert(std::get<bool>(*doc.evaluated_property(card, prop::Visible)));
    assert(doc.redo());
    assert(!std::get<bool>(*doc.evaluated_property(card, prop::Visible)));
}
} // namespace

int main()
{
    test_transaction_multi_command_and_rollback();
    test_evaluation_is_unified_and_non_mutating();
    test_inspector_shows_evaluated_and_auto_keys();
    test_visible_checkbox_auto_key();
    std::printf("test_editor_phase53: all passed\n");
    return 0;
}
