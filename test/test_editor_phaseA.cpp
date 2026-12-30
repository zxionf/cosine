// 阶段 A：画布直接操作 / 多选 / 时间轴编辑 / 导出配置 UI
#include "cosine/app/export_dialog.hpp"
#include "cosine/document/document.hpp"
#include "cosine/panels/timeline_panel.hpp"
#include "cosine/views/scene_view.hpp"
#include "cosine/views/timeline_view.hpp"

#include "model/command.hpp"
#include "model/easing.hpp"
#include "model/property.hpp"
#include "model/scene.hpp"
#include "model/timeline.hpp"
#include "export/video_export.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/layout/scroll_mode.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace xel;

scene::NodeId find_named(const scene::Scene& scene, const std::string& name)
{
    for (const auto& [id, node] : scene.nodes()) {
        if (node.name == name) return id;
    }
    return scene::kInvalidNode;
}

bool near(float a, float b, float eps = 1.0e-3f)
{
    return std::fabs(a - b) <= eps;
}

void test_canvas_direct_operations()
{
    scene::Scene scene;
    const scene::NodeId a = scene.create(scene::NodeType::Shape, "A");
    scene.find(a)->transform.position = {400.0f, 300.0f};
    scene.find(a)->size = {100.0f, 80.0f};
    const scene::NodeId b = scene.create(scene::NodeType::Shape, "B");
    scene.find(b)->transform.position = {600.0f, 300.0f};
    scene.find(b)->size = {80.0f, 60.0f};

    ui::SceneView view(&scene);
    view.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
    view.set_canvas_size({1280.0f, 720.0f});
    view.set_zoom(1.0f);
    view.set_pan({0.0f, 0.0f});
    view.set_snap_pixel(true);
    view.set_snap_grid(false);

    std::vector<scene::NodeId> selected;
    std::vector<ui::CanvasNodeEdit> preview_edits;
    std::vector<ui::CanvasNodeEdit> end_edits;
    int begins = 0;
    view.set_on_select_many([&](const std::vector<scene::NodeId>& ids) { selected = ids; });
    view.set_on_transform_begin([&] { ++begins; });
    view.set_on_transform_preview([&](const std::vector<ui::CanvasNodeEdit>& edits) {
        preview_edits = edits;
    });
    view.set_on_transform_end([&](const std::vector<ui::CanvasNodeEdit>& edits) {
        end_edits = edits;
    });

    const glm::vec2 center_a = view.scene_to_view({450.0f, 340.0f});
    view.on_mouse_down(center_a, 0);
    view.on_mouse_up(center_a, 0);
    assert(selected.size() == 1 && selected[0] == a);
    assert(begins == 0); // 点击不拖不产生事务

    // 拖动移动 + 像素吸附
    view.on_mouse_down(center_a, 0);
    view.on_mouse_move(center_a + glm::vec2{20.0f, 10.0f});
    assert(begins == 1);
    assert(preview_edits.size() == 1 && preview_edits[0].position.has_value());
    assert(near(preview_edits[0].position->x, 420.0f));
    assert(near(preview_edits[0].position->y, 310.0f));
    view.on_mouse_up(center_a + glm::vec2{20.0f, 10.0f}, 0);
    assert(end_edits.size() == 1);

    // 网格吸附
    view.set_snap_grid(true);
    view.on_mouse_down(center_a, 0);
    view.on_mouse_move(center_a + glm::vec2{12.0f, 7.0f});
    assert(!preview_edits.empty() && preview_edits[0].position.has_value());
    assert(near(preview_edits[0].position->x, 410.0f));
    assert(near(preview_edits[0].position->y, 310.0f));
    view.on_mouse_up(center_a + glm::vec2{12.0f, 7.0f}, 0);
    view.set_snap_grid(false);

    // 缩放：右下角控制点
    const glm::vec2 br = view.scene_to_view({500.0f, 380.0f});
    view.on_mouse_down(br, 0);
    view.on_mouse_move(br + glm::vec2{30.0f, 20.0f});
    assert(!preview_edits.empty() && preview_edits[0].size.has_value());
    assert(near(preview_edits[0].size->x, 130.0f));
    assert(near(preview_edits[0].size->y, 100.0f));
    view.on_mouse_up(br + glm::vec2{30.0f, 20.0f}, 0);

    // 旋转控制点
    const glm::vec2 center_view = view.scene_to_view({450.0f, 340.0f});
    const glm::vec2 top_view = view.scene_to_view({450.0f, 300.0f});
    glm::vec2 dir = top_view - center_view;
    const float len = glm::length(dir);
    assert(len > 1.0f);
    dir /= len;
    const glm::vec2 rotate_handle = top_view + dir * 26.0f;
    view.on_mouse_down(rotate_handle, 0);
    view.on_mouse_move(center_view + glm::vec2{100.0f, 0.0f});
    assert(!preview_edits.empty() && preview_edits[0].rotation.has_value());
    assert(std::fabs(preview_edits[0].rotation.value()) > 0.5f);
    view.on_mouse_up(center_view + glm::vec2{100.0f, 0.0f}, 0);

    // 框选多选
    const glm::vec2 box_start = view.scene_to_view({300.0f, 200.0f});
    const glm::vec2 box_end = view.scene_to_view({720.0f, 450.0f});
    selected.clear();
    view.on_mouse_down(box_start, 0);
    view.on_mouse_move(box_end);
    view.on_mouse_up(box_end, 0);
    assert(selected.size() == 2);

    // 多选一起拖动
    view.set_selections({a, b});
    view.on_mouse_down(center_a, 0);
    view.on_mouse_move(center_a + glm::vec2{15.0f, 0.0f});
    assert(preview_edits.size() == 2);
    view.on_mouse_up(center_a + glm::vec2{15.0f, 0.0f}, 0);

    // 锁定节点不参与画布命中
    scene.find(b)->locked = true;
    const glm::vec2 center_b = view.scene_to_view({640.0f, 330.0f});
    assert(view.node_at(center_b) == scene::kInvalidNode);
    scene.find(b)->locked = false;
    assert(view.node_at(center_b) == b);
}

void test_document_multi_selection_and_transactions()
{
    editor::Document document;
    const scene::NodeId card = document.demo_card();
    const scene::NodeId title = find_named(document.scene(), "Title");
    assert(card != scene::kInvalidNode && title != scene::kInvalidNode);

    document.set_selection({card, title});
    assert(document.selected() == title);
    assert(document.selected_nodes().size() == 2);
    assert(document.is_selected(card) && document.is_selected(title));

    document.select(card, true);
    assert(!document.is_selected(card));
    assert(document.selected() == title);
    document.select(card, true);
    assert(document.is_selected(card));

    const scene::NodeId original_parent = document.scene().find(title)->parent;
    // 事务内直接改模型（层级/锁定/隐藏/layer），一次 commit/undo 全部回滚
    auto transaction = document.begin_transaction("node edit");
    assert(transaction.active());
    document.scene().find(title)->locked = true;
    document.scene().find(title)->visible = false;
    document.scene().find(title)->layer = 5;
    document.scene().set_parent(title, card);
    assert(transaction.commit());
    assert(document.scene().find(title)->locked);
    assert(!document.scene().find(title)->visible);
    assert(document.scene().find(title)->layer == 5);
    assert(document.scene().find(title)->parent == card);

    assert(document.undo());
    assert(!document.scene().find(title)->locked);
    assert(document.scene().find(title)->visible);
    assert(document.scene().find(title)->layer == 0);
    assert(document.scene().find(title)->parent == original_parent);
    assert(document.redo());
    assert(document.scene().find(title)->locked);
}

void test_timeline_panel_key_edits()
{
    using namespace xel::model;
    editor::Document document;
    editor::TimelinePanel panel(document, [] {}, [](std::string) {}, [](float) {});
    auto& view = panel.view();
    const scene::NodeId card = document.demo_card();
    const scene::NodeId title = find_named(document.scene(), "Title");
    assert(card != scene::kInvalidNode && title != scene::kInvalidNode);

    const Track* position = document.timeline().find_track(card, prop::Position);
    assert(position != nullptr && position->keys().size() == 2);

    // 多选复制 / 粘贴关键帧
    document.timeline().set_duration(5.0f);
    view.select_keys({ui::KeyRef{0, 0.0f}, ui::KeyRef{0, 2.0f}});
    panel.copy_selected_keys();
    view.set_time(1.0f);
    panel.paste_keys();
    position = document.timeline().find_track(card, prop::Position);
    assert(position != nullptr);
    assert(position->find_key(1.0f) != nullptr);
    assert(position->find_key(3.0f) != nullptr);
    assert(document.undo());
    position = document.timeline().find_track(card, prop::Position);
    assert(position != nullptr && position->find_key(1.0f) == nullptr);

    // 缓动编辑（多选应用）
    view.select_keys({ui::KeyRef{0, 0.0f}, ui::KeyRef{0, 2.0f}});
    panel.apply_easing_to_selection(Easing::EaseIn);
    position = document.timeline().find_track(card, prop::Position);
    assert(position != nullptr);
    assert(position->find_key(0.0f)->easing == Easing::EaseIn);
    assert(position->find_key(2.0f)->easing == Easing::EaseIn);
    assert(document.undo());
    assert(document.timeline().find_track(card, prop::Position)->find_key(0.0f)->easing
           == Easing::Linear);

    // 添加轨道 / 删除轨道
    document.select(title);
    panel.add_track_for_selection();
    const Track* title_track = document.timeline().find_track(title, prop::Position);
    assert(title_track != nullptr);
    assert(document.undo());
    assert(document.timeline().find_track(title, prop::Position) == nullptr);

    document.select(card);
    view.select_keys({ui::KeyRef{0, 0.0f}});
    panel.remove_selected_track();
    assert(document.timeline().find_track(card, prop::Position) == nullptr);
    assert(document.undo());
    assert(document.timeline().find_track(card, prop::Position) != nullptr);
}

void test_export_dialog_config_and_progress()
{
    ui::UIRoot root(0.0f, 0.0f, 800.0f, 600.0f);
    editor::ExportDialog dialog(root);
    xel::exporting::VideoExportConfig config = dialog.build_config();
    assert(config.spec.width == 1920u && config.spec.height == 1080u);
    assert(config.spec.fps == 30.0f);
    assert(config.spec.frame_count == 60u);
    assert(config.backend == xel::exporting::EncoderBackend::Auto);
    assert(config.hardware == xel::exporting::HardwareEncoder::None);
    assert(config.hardware_fallback);
    assert(config.crf == 20 && config.bitrate_kbps == 0 && config.preset == "medium");
    assert(config.color.background.w == 1.0f);
    dialog.set_default_output_path("build/ui_export.mp4");
    dialog.set_project_defaults(1280.0f, 720.0f, 24.0f, 48.0f);
    config = dialog.build_config();
    assert(config.output_path == "build/ui_export.mp4");
    assert(config.spec.width == 1280u && config.spec.height == 720u);
    assert(config.spec.fps == 24.0f && config.spec.frame_count == 48u);

    // 导出弹窗内容超出窗口高度时必须能滚动（视口不被内容撑开）
    dialog.show();
    root.set_size({900.0f, 700.0f});
    root.layout();
    root.clear_layout_dirty();
    ui::ScrollPanel* page = dialog.page_for_tests();
    assert(page != nullptr);
    ui::ScrollView* scroll = page->scroll_view();
    assert(scroll != nullptr);
    assert(page->bounds().size.y > 100.0f);
    assert(scroll->content_size().y > scroll->viewport_size().y);
    scroll->set_scroll_mode(ui::ScrollMode::Line);
    const float before_scroll = scroll->scroll_offset();
    const glm::vec2 center = page->bounds().pos + page->bounds().size * 0.5f;
    assert(scroll->on_scroll(center, {0.0f, -120.0f}));
    assert(scroll->scroll_offset() > before_scroll);
    dialog.hide();
    root.layout();

    xel::exporting::ExportProgress progress;
    progress.frames_total = 120;
    progress.frames_completed = 60;
    dialog.set_progress(progress, true, "exporting", false, false);
    dialog.set_progress(progress, false, "exported", true, true);
}

} // namespace

int main()
{
    test_canvas_direct_operations();
    test_document_multi_selection_and_transactions();
    test_timeline_panel_key_edits();
    test_export_dialog_config_and_progress();
    std::printf("test_editor_phaseA: all passed\n");
    return 0;
}
