#include "cosine/views/timeline_view.hpp"
#include "ui/system/uicontext.hpp"

#include "model/easing.hpp"
#include "model/property.hpp"
#include "model/serialize.hpp"
#include "model/timeline.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
namespace prop = xel::model::prop;
using xel::model::deserialize;
using xel::model::Easing;
using xel::model::Keyframe;
using xel::model::Project;
using xel::model::serialize;
using xel::model::Timeline;
using xel::ui::TimelineView;

constexpr float kEps = 1.0e-3f;

// set_key_time 必须保持关键帧有序
void test_set_key_time_keeps_order()
{
    Timeline timeline;
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({0.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    track.add_key({2.0f, glm::vec2{1.0f, 1.0f}, Easing::Linear});
    track.add_key({4.0f, glm::vec2{2.0f, 2.0f}, Easing::Linear});

    assert(track.set_key_time(2.0f, 3.0f));
    const auto& keys = track.keys();
    assert(keys.size() == 3);
    assert(std::fabs(keys[0].time - 0.0f) < kEps);
    assert(std::fabs(keys[1].time - 3.0f) < kEps);
    assert(std::fabs(keys[2].time - 4.0f) < kEps);
    // 移动后值保持不变
    assert(std::fabs(std::get<glm::vec2>(keys[1].value).x - 1.0f) < kEps);

    // 移到最前 顺序重排
    assert(track.set_key_time(4.0f, 0.5f));
    assert(std::fabs(track.keys()[0].time - 0.0f) < kEps);
    assert(std::fabs(track.keys()[1].time - 0.5f) < kEps);
    assert(std::fabs(track.keys()[2].time - 3.0f) < kEps);

    // 找不到时返回 false
    assert(!track.set_key_time(9.0f, 1.0f));
}

// 点击标尺 → seek 到对应时间
void test_click_ruler_seeks()
{
    Timeline timeline;
    timeline.set_duration(5.0f);

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    float seeked = -1.0f;
    view.set_on_seek([&seeked](float seconds) { seeked = seconds; });

    // track_left = 160 左侧留 8px；2s → 168 + 200 = 368
    assert(view.on_mouse_down({368.0f, 12.0f}, 0));
    assert(std::fabs(seeked - 2.0f) < kEps);
    assert(std::fabs(view.time() - 2.0f) < kEps);

    // 超出 duration 时被夹住
    assert(view.on_mouse_down({2000.0f, 12.0f}, 0));
    assert(std::fabs(seeked - 5.0f) < kEps);
}

// 拖动关键帧改时间
void test_drag_keyframe()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    int moved = 0;
    view.set_on_key_moved([&moved] { ++moved; });

    // 1s 的关键帧：x = 168 + 100 = 268 首行中心 y = 34 + 18 = 52
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.selected_track() == 0);
    assert(std::fabs(view.selected_time() - 1.0f) < kEps);

    // 拖到 3s（x = 468）
    assert(view.on_mouse_move({468.0f, 52.0f}));
    assert(moved >= 1);
    assert(std::fabs(view.selected_time() - 3.0f) < kEps);
    assert(std::fabs(track.keys()[0].time - 3.0f) < kEps);

    // 松开后不再响应移动
    assert(view.on_mouse_up({468.0f, 52.0f}, 0));
    assert(!view.on_mouse_move({568.0f, 52.0f}));
}

// 拖播放头应连续跟随
void test_drag_playhead()
{
    Timeline timeline;
    timeline.set_duration(5.0f);

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    float seeked = -1.0f;
    view.set_on_seek([&seeked](float seconds) { seeked = seconds; });

    // 在标尺区域按下 1s（x = 168 + 100 = 268 y 在标尺内）
    assert(view.on_mouse_down({268.0f, 10.0f}, 0));
    assert(std::fabs(seeked - 1.0f) < kEps);

    // 拖到 3s（x = 468）→ 播放头连续跟随
    assert(view.on_mouse_move({468.0f, 10.0f}));
    assert(std::fabs(seeked - 3.0f) < kEps);
    assert(std::fabs(view.time() - 3.0f) < kEps);

    // 松开后不再跟随
    assert(view.on_mouse_up({468.0f, 10.0f}, 0));
    assert(!view.on_mouse_move({568.0f, 10.0f}));
}

// 点击左侧标签区不应 seek
void test_click_label_column_ignored()
{
    Timeline timeline;
    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    float seeked = -1.0f;
    view.set_on_seek([&seeked](float seconds) { seeked = seconds; });
    assert(!view.on_mouse_down({40.0f, 80.0f}, 0));
    assert(seeked < 0.0f);
}

// 右键只上报上下文菜单（实际删除由编辑器走 RemoveKeyCommand）
void test_right_click_reports_context_menu()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    glm::vec2 menu_pos{0.0f, 0.0f};
    bool menu_on_key = false;
    std::size_t menu_keys = 0;
    view.set_on_context_menu([&](glm::vec2 pos, bool on_key, std::size_t keys) {
        menu_pos = pos;
        menu_on_key = on_key;
        menu_keys = keys;
    });

    // x = 168 + 100 = 268；首行中心 y = 34 + 18 = 52
    assert(view.on_right_click({268.0f, 52.0f}));
    assert(menu_on_key);
    assert(menu_keys == 1);
    assert(std::fabs(menu_pos.x - 268.0f) < kEps);
    // 右键不直接改数据 交给命令栈
    assert(timeline.tracks().size() == 1);
    assert(timeline.tracks()[0].keys().size() == 1);

    // 点轨道空白：仍弹菜单 但不带关键帧上下文
    menu_on_key = true;
    menu_keys = 9;
    assert(view.on_right_click({600.0f, 200.0f}));
    assert(!menu_on_key);
    assert(menu_keys == 0);
}

// 双击只上报插值切换（from → to）
void test_double_click_cycles_easing()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    int cycled_track = -1;
    float cycled_time = -1.0f;
    Easing from = Easing::CubicBezier;
    Easing to = Easing::CubicBezier;
    view.set_on_cycle_easing([&](int track_index, float time, Easing f, Easing t) {
        cycled_track = track_index;
        cycled_time = time;
        from = f;
        to = t;
    });

    assert(view.on_double_click({268.0f, 52.0f}, 0));
    assert(cycled_track == 0);
    assert(std::fabs(cycled_time - 1.0f) < kEps);
    assert(from == Easing::Linear);
    assert(to == Easing::EaseIn);

    // 双击不改数据 也不改时间
    assert(timeline.tracks()[0].keys()[0].easing == Easing::Linear);
    assert(std::fabs(timeline.tracks()[0].keys()[0].time - 1.0f) < kEps);
}

// 框选多个关键帧 拖动其中一个 → 全部同步平移
void test_box_select_and_move()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    track.add_key({2.0f, glm::vec2{1.0f, 1.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    // 从轨道区空白开始框选 矩形盖住 x=268（1s）与 x=368（2s）两个菱形
    assert(view.on_mouse_down({200.0f, 40.0f}, 0));
    assert(view.on_mouse_move({420.0f, 70.0f}));
    assert(view.on_mouse_up({420.0f, 70.0f}, 0));
    assert(view.selection_count() == 2);

    // 拖其中一个右移 1s 两个一起走
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.on_mouse_move({368.0f, 52.0f}));
    view.on_mouse_up({368.0f, 52.0f}, 0);

    const auto& keys = timeline.tracks()[0].keys();
    assert(keys.size() == 2);
    assert(std::fabs(keys[0].time - 2.0f) < kEps);
    assert(std::fabs(keys[1].time - 3.0f) < kEps);
}

// 拖动会吸附到整秒
void test_drag_snaps_to_second()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    // 拖到 2.03s（x = 168 + 203 = 371）→ 吸附到 2.0s
    assert(view.on_mouse_move({371.0f, 52.0f}));
    assert(std::fabs(track.keys()[0].time - 2.0f) < kEps);
}
} // namespace

// 编辑后存盘读回：时间轴内容一致
// 多选拖动只上报一次（批量） 编辑器据此合成一条复合命令
void test_batch_move_report()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    track.add_key({2.0f, glm::vec2{1.0f, 1.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    int calls = 0;
    std::size_t batch = 0;
    view.set_on_move_end([&calls, &batch](const std::vector<xel::ui::KeyMove>& moves) {
        ++calls;
        batch = moves.size();
    });

    // 框选两个关键帧 然后拖动其中一个
    assert(view.on_mouse_down({200.0f, 40.0f}, 0));
    assert(view.on_mouse_move({420.0f, 70.0f}));
    assert(view.on_mouse_up({420.0f, 70.0f}, 0));
    assert(view.selection_count() == 2);

    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.on_mouse_move({368.0f, 52.0f}));
    view.on_mouse_up({368.0f, 52.0f}, 0);

    assert(calls == 1);
    assert(batch == 2);
}

// Shift/Ctrl 点击切换单个关键帧的选中状态（追加 / 移除）
void test_shift_click_toggles_selection()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    track.add_key({2.0f, glm::vec2{1.0f, 1.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    xel::ui::UIContext ctx;
    view.set_context(&ctx);

    // 普通点击：单选第二个
    assert(view.on_mouse_down({368.0f, 52.0f}, 0));
    view.on_mouse_up({368.0f, 52.0f}, 0);
    assert(view.selection_count() == 1);

    // Shift 点击第一个：追加成两个
    ctx.modifiers = xel::event::Modifier::Shift;
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    view.on_mouse_up({268.0f, 52.0f}, 0);
    assert(view.selection_count() == 2);

    // Shift 再点一次第一个：取消 回到一个
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    view.on_mouse_up({268.0f, 52.0f}, 0);
    assert(view.selection_count() == 1);

    // Ctrl 同样算追加
    ctx.modifiers = xel::event::Modifier::Control;
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    view.on_mouse_up({268.0f, 52.0f}, 0);
    assert(view.selection_count() == 2);
}

// 拖动关键帧事务边界：按下开始 / 松手提交 / 未移动取消
void test_move_transaction_callbacks()
{
    Timeline timeline;
    timeline.set_duration(5.0f);
    auto& track = timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    int begins = 0;
    int ends = 0;
    int cancels = 0;
    view.set_on_move_begin([&] { ++begins; });
    view.set_on_move_end([&](const std::vector<xel::ui::KeyMove>&) { ++ends; });
    view.set_on_move_cancel([&] { ++cancels; });

    // 点击关键帧但不移动：取消事务 不产生提交
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.on_mouse_up({268.0f, 52.0f}, 0));
    assert(begins == 1 && ends == 0 && cancels == 1);

    // 真正拖动：提交一次
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.on_mouse_move({368.0f, 52.0f}));
    assert(view.on_mouse_up({368.0f, 52.0f}, 0));
    assert(begins == 2 && ends == 1 && cancels == 1);
}

void test_edit_then_round_trip()
{
    Project project;
    project.timeline.set_duration(4.0f);
    auto& track = project.timeline.add_track(1, prop::Position);
    track.add_key({1.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});

    TimelineView view(&project.timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    // 把 1s 的关键帧拖到 2s
    assert(view.on_mouse_down({268.0f, 52.0f}, 0));
    assert(view.on_mouse_move({368.0f, 52.0f}));
    view.on_mouse_up({368.0f, 52.0f}, 0);
    assert(std::fabs(project.timeline.tracks()[0].keys()[0].time - 2.0f) < kEps);

    const std::vector<std::uint8_t> bytes = serialize(project);
    Project restored;
    std::string error;
    assert(deserialize(bytes, restored, &error));

    assert(restored.timeline.tracks().size() == 1);
    const auto& keys = restored.timeline.tracks()[0].keys();
    assert(keys.size() == 1);
    assert(std::fabs(keys[0].time - 2.0f) < kEps);
    assert(restored.timeline.tracks()[0].node() == 1);
    assert(restored.timeline.tracks()[0].property() == prop::Position);
}

void test_grouped_rows_and_collapse()
{
    Project project;
    project.timeline.set_duration(4.0f);
    project.timeline.add_track(1, prop::Position).add_key({1.0f, glm::vec2{0.0f, 0.0f}});
    project.timeline.add_track(1, prop::Scale).add_key({1.0f, glm::vec2{1.0f, 1.0f}});
    project.timeline.add_track(2, prop::Position).add_key({2.0f, glm::vec2{0.0f, 0.0f}});

    xel::scene::Scene scene;
    TimelineView view(&project.timeline);
    view.set_scene(&scene);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    // 2 个节点标题 + 3 条属性行
    assert(view.visible_row_count() == 5);

    // 点第一行标题（y = ruler 34 + 11）折叠该节点
    assert(view.on_mouse_down({40.0f, 45.0f}, 0));
    assert(view.is_collapsed(1));
    assert(view.visible_row_count() == 3); // 2 标题 + 1 剩余属性行

    // 再点一次展开
    assert(view.on_mouse_down({40.0f, 45.0f}, 0));
    assert(!view.is_collapsed(1));
    assert(view.visible_row_count() == 5);
}

void test_double_click_adds_key()
{
    Project project;
    project.timeline.set_duration(4.0f);
    project.timeline.add_track(1, prop::Position).add_key({1.0f, glm::vec2{0.0f, 0.0f}});

    TimelineView view(&project.timeline);
    view.set_group_by_node(false);
    view.set_pixels_per_second(100.0f);
    view.arrange({{0.0f, 0.0f}, {800.0f, 300.0f}});

    int added_track = -1;
    float added_time = -1.0f;
    view.set_on_add_key([&](int track, float time) {
        added_track = track;
        added_time = time;
    });

    // 轨道行空白处双击 → 在该时间点添加关键帧
    assert(view.on_double_click({368.0f, 52.0f}, 0));
    assert(added_track == 0);
    assert(std::fabs(added_time - 2.0f) < kEps);
}

int main()
{
    test_set_key_time_keeps_order();
    test_click_ruler_seeks();
    test_drag_playhead();
    test_drag_keyframe();
    test_click_label_column_ignored();
    test_right_click_reports_context_menu();
    test_double_click_cycles_easing();
    test_drag_snaps_to_second();
    test_box_select_and_move();
    test_move_transaction_callbacks();
    test_edit_then_round_trip();
    test_grouped_rows_and_collapse();
    test_double_click_adds_key();
    test_batch_move_report();
    test_shift_click_toggles_selection();
    std::printf("test_ui_timeline_view: all passed\n");
    return 0;
}
