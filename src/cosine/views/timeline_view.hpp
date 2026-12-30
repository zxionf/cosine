#pragma once

#include "graphics/shapes.hpp"

#include "events/key_code.hpp"
#include "model/property.hpp"
#include "model/scene.hpp"
#include "model/timeline.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/node.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>
#include <cstddef>
#include <utility>

namespace xel::ui
{
// 拖动结束上报的一条关键帧位移 一次拖动可能带多个关键帧
// 编辑器据此合成一条复合命令（整组可撤销）
struct KeyMove
{
    int track = -1;
    float from = 0.0f;
    float to = 0.0f;
};

// 关键帧引用（轨道索引 + 时间）
struct KeyRef
{
    int track = -1;
    float time = 0.0f;
};

// 时间轴编辑视图：标尺 + 按节点分组的轨道 + 关键帧 + 播放头
// 只依赖 model::Timeline/Scene；点击标尺 seek 拖动关键帧改时间
class TimelineView : public Node
{
public:
    explicit TimelineView(model::Timeline* timeline = nullptr) : timeline_(timeline) {}

    void set_timeline(model::Timeline* timeline)
    {
        timeline_ = timeline;
        selection_.clear();
        scroll_v_.jump_to(0.0f);
        scroll_h_.jump_to(0.0f);
        mark_layout_dirty();
    }
    model::Timeline* timeline() const { return timeline_; }

    // 节点名与属性名用于行标签；空指针时退回 id
    void set_scene(const scene::Scene* scene) { scene_ = scene; }

    void set_time(float seconds) { playhead_ = std::max(0.0f, seconds); }
    float time() const { return playhead_; }

    // ── 缩放 / 滚动 / 吸附 / 分组 ──
    void set_pixels_per_second(float pixels);
    float pixels_per_second() const { return pps_; }
    void zoom_by(float factor);
    void fit_duration();
    float scroll_y() const { return scroll_v_.offset(); }
    void set_scroll_y(float pixels);
    float scroll_x() const { return scroll_h_.offset(); }
    void set_scroll_x(float pixels);
    void set_snap(bool enabled) { snap_ = enabled; }
    bool snap() const { return snap_; }
    void set_group_by_node(bool grouped) { grouped_ = grouped; }
    bool group_by_node() const { return grouped_; }
    bool is_collapsed(scene::NodeId node) const { return collapsed_.count(node) != 0; }
    void toggle_collapsed(scene::NodeId node);
    std::size_t visible_row_count() const { return rows().size(); }

    // ── 选中 ──
    int selected_track() const { return selected_track_; }
    float selected_time() const { return selected_time_; }
    std::size_t selection_count() const { return selection_.size(); }
    std::vector<KeyRef> selected_keys() const { return selection_; }
    void clear_selection();
    void select_keys(const std::vector<KeyRef>& refs);
    model::Easing selected_easing() const;

    void set_selected_node(scene::NodeId node) { selected_node_ = node; }
    scene::NodeId selected_node() const { return selected_node_; }

    // ── 回调 ──
    void set_on_seek(std::function<void(float)> handler) { on_seek_ = std::move(handler); }
    void set_on_key_moved(std::function<void()> handler) { on_key_moved_ = std::move(handler); }
    void set_on_changed(std::function<void()> handler) { on_changed_ = std::move(handler); }
    void set_on_selection_changed(std::function<void()> handler)
    {
        on_selection_changed_ = std::move(handler);
    }
    // 拖动关键帧事务边界：开始抓取前/结束提交/无位移取消
    void set_on_move_begin(std::function<void()> handler)
    {
        move_begin_ = std::move(handler);
    }
    void set_on_move_end(std::function<void(const std::vector<KeyMove>&)> handler)
    {
        move_end_ = std::move(handler);
    }
    void set_on_move_cancel(std::function<void()> handler)
    {
        move_cancel_ = std::move(handler);
    }
    // 单条删除（兼容旧调用）：右键/Delete 时逐条上报
    void set_on_remove_key(std::function<void(int, float)> handler)
    {
        remove_key_ = std::move(handler);
    }
    // 批量删除：优先于单条回调；一次删除多选时只产生一条复合命令
    void set_on_remove_keys(std::function<void(const std::vector<KeyRef>&)> handler)
    {
        remove_keys_ = std::move(handler);
    }
    // 双击轨道空白：在该时间点添加关键帧
    void set_on_add_key(std::function<void(int, float)> handler)
    {
        add_key_ = std::move(handler);
    }
    // 右键上报：点关键帧时自动选中它（on_key=true）然后弹菜单
    // 菜单内容（删帧 / 缓动 / 播放控制）由产品层组装 ui 层不认识菜单
    void set_on_context_menu(std::function<void(glm::vec2, bool on_key, std::size_t)> handler)
    {
        on_context_menu_ = std::move(handler);
    }

    // 供右键菜单里的「Delete Key」调用：走同一套 emit_remove
    void request_remove(const std::vector<KeyRef>& refs)
    {
        emit_remove(refs);
        selection_.clear();
        selected_track_ = -1;
    }
    void set_on_cycle_easing(
        std::function<void(int, float, model::Easing, model::Easing)> handler)
    {
        cycle_easing_ = std::move(handler);
    }

    glm::vec2 measure(glm::vec2) override { return clamp_size(preferred_size()); }

    void paint(PaintContext& ctx) const override;

    bool focusable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    bool on_right_click(glm::vec2 pos) override;
    bool on_double_click(glm::vec2 pos, int button) override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_key_down(event::KeyCode key, event::Modifier mods) override;

    // 行布局：header + property y 已含滚动偏移
    struct Row
    {
        bool header = false;
        int track = -1;
        scene::NodeId node = scene::kInvalidNode;
        float y = 0.0f;
        float height = 0.0f;
    };

private:
    struct KeyHit
    {
        int track = -1;
        float time = 0.0f;
        bool valid() const { return track >= 0; }
    };

    // 拖动中的关键帧：origin 是拖动前时间 current 是当前位置
    struct DragOrigin
    {
        int track = -1;
        float origin = 0.0f;
        float current = 0.0f;
    };

    std::vector<Row> rows() const;
    float layout_height() const;
    void clamp_scroll();
    std::optional<Row> row_at(glm::vec2 pos) const;

    bool modifiers_extend() const;
    bool is_selected(int track, float time) const;
    float snap_time(float seconds) const;
    void capture_drag_origins();
    void collect_box_selection();
    void emit_remove(const std::vector<KeyRef>& refs);

    float ruler_height() const { return 34.0f; }
    float row_height() const { return 24.0f; }
    float header_height() const { return 22.0f; }
    float label_width() const { return 160.0f; }
    float track_left() const { return bounds_.pos.x + label_width(); }
    float track_area_width() const { return std::max(10.0f, bounds_.size.x - label_width()); }

    float x_at_time(float seconds) const
    {
        return track_left() + 8.0f + seconds * pps_ - scroll_h_.offset();
    }
    float time_at_x(float x) const
    {
        return (x - track_left() - 8.0f + scroll_h_.offset()) / pps_;
    }

    float tick_step() const;
    std::string node_label(scene::NodeId node) const;
    std::string property_label(model::PropertyId property) const;
    KeyHit hit_key(glm::vec2 pos) const;

    model::Timeline* timeline_ = nullptr;
    const scene::Scene* scene_ = nullptr;
    float playhead_ = 0.0f;
    float pps_ = 120.0f;
    // 两轴滚动状态（clamp / 平滑 / 像素对齐与其它容器同一实现）
    // 步长固定 40 / 30：时间轴是域视图，手感不改主题
    ScrollState scroll_h_{};
    ScrollState scroll_v_{};
    bool snap_ = true;
    bool grouped_ = true;
    std::unordered_set<scene::NodeId> collapsed_;

    int selected_track_ = -1;
    float selected_time_ = 0.0f;
    std::vector<KeyRef> selection_;
    scene::NodeId selected_node_ = scene::kInvalidNode;

    bool scrubbing_ = false;
    bool box_selecting_ = false;
    glm::vec2 box_start_{0.0f, 0.0f};
    glm::vec2 box_end_{0.0f, 0.0f};
    float primary_origin_ = 0.0f;
    float drag_start_time_ = 0.0f;
    std::vector<DragOrigin> drag_origins_;

    void notify_selection_changed() const
    {
        if (on_selection_changed_) on_selection_changed_();
    }

    std::function<void(float)> on_seek_;
    std::function<void()> on_selection_changed_;
    std::function<void()> on_key_moved_;
    std::function<void()> on_changed_;
    std::function<void()> move_begin_;
    std::function<void(const std::vector<KeyMove>&)> move_end_;
    std::function<void()> move_cancel_;
    std::function<void(int, float)> remove_key_;
    std::function<void(const std::vector<KeyRef>&)> remove_keys_;
    std::function<void(int, float)> add_key_;
    std::function<void(glm::vec2, bool, std::size_t)> on_context_menu_;
    std::function<void(int, float, model::Easing, model::Easing)> cycle_easing_;
};
} // namespace xel::ui
