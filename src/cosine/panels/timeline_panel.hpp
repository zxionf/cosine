#pragma once

#include "document/document.hpp"
#include "model/command.hpp"
#include "ui/node.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace xel::ui
{
class TimelineView;
class DragFloat;
class Checkbox;
class Dropdown;
}

namespace xel::editor
{
class PreviewPane;

// 时间轴面板：工具条（缩放 / 时长 / 帧率 / 循环 / 吸附 / 增删关键帧）+ TimelineView
class TimelinePanel
{
public:
    TimelinePanel(Document& document, std::function<void()> on_edited,
                  std::function<void(std::string)> status, std::function<void(float)> on_seek);
    ~TimelinePanel();

    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }

    void set_time(float seconds);
    ui::TimelineView& view() { return *view_; }

    // 右键菜单 / 工具栏共用的两个动作（不重复实现命令合成）
    void delete_selected_keys();
    void add_key_for_selection();
    void copy_selected_keys();
    void paste_keys();
    void add_track_for_selection();
    void remove_selected_track();
    void apply_easing_to_selection(model::Easing easing);

private:
    void bind(Document& document);
    void build_toolbar();
    void sync_options();

    void add_key_at(int track, float time);
    model::TimelineOptions current_options() const;
    void begin_options_edit();
    void commit_options_edit();
    void rollback_options_edit();
    void push_options(model::TimelineOptions before);
    void sync_easing_from_selection();

    struct KeyClip
    {
        scene::NodeId node = scene::kInvalidNode;
        model::PropertyId property = model::kInvalidProperty;
        float offset = 0.0f;
        model::Keyframe key;
    };

    Document* document_ = nullptr;
    std::function<void()> on_edited_;
    std::function<void(std::string)> status_;

    std::unique_ptr<ui::Node> owned_;
    PreviewPane* pane_ = nullptr;
    ui::TimelineView* view_ = nullptr;
    ui::DragFloat* duration_ = nullptr;
    ui::DragFloat* fps_ = nullptr;
    ui::Checkbox* loop_ = nullptr;
    ui::Checkbox* snap_ = nullptr;
    ui::Dropdown* easing_ = nullptr;
    std::vector<KeyClip> key_clipboard_;
    bool options_edit_active_ = false;
    model::TimelineOptions options_before_{};
    Document::Transaction options_transaction_;
    Document::Transaction move_transaction_;
};
} // namespace xel::editor
