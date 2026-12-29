#include "timeline_panel.hpp"

#include "model/command.hpp"
#include "shell/metrics.hpp"
#include "ui/node.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "views/preview_pane.hpp"
#include "views/timeline_view.hpp"

#include <cmath>
#include <utility>
#include <vector>

namespace xel::editor
{
namespace
{
constexpr float kToolbarHeight = 30.0f;
}

TimelinePanel::TimelinePanel(Document& document, std::function<void()> on_edited,
                             std::function<void(std::string)> status,
                             std::function<void(float)> on_seek)
    : document_(&document), on_edited_(std::move(on_edited)), status_(std::move(status))
{
    auto view = std::make_unique<ui::TimelineView>(&document.timeline());
    view_ = view.get();
    view_->set_scene(&document.scene());
    view_->set_pixels_per_second(120.0f);
    view_->set_min_size({400.0f, 120.0f});
    view_->set_on_seek(std::move(on_seek));

    auto pane = std::make_unique<PreviewPane>(std::move(view), nullptr, 0.0f);
    pane_ = pane.get();
    owned_ = std::move(pane);
    build_toolbar();

    bind(document);
}

TimelinePanel::~TimelinePanel() = default;

void TimelinePanel::build_toolbar()
{
    auto bar = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, kToolbarHeight);
    bar->set_spacing(4.0f);
    bar->set_padding(4.0f);
    bar->set_cross_align(ui::Align::center_left());

    auto add_button = [&bar](std::string label, std::function<void()> run) {
        bar->add(std::make_unique<ui::Button>(std::move(label), std::move(run)));
    };

    add_button("-", [this] { view_->zoom_by(1.0f / 1.25f); });
    add_button("+", [this] { view_->zoom_by(1.25f); });
    add_button("Fit", [this] { view_->fit_duration(); });

    add_button("+ Key", [this] { add_key_for_selection(); });
    add_button("- Key", [this] { delete_selected_keys(); });

    auto duration = std::make_unique<ui::DragFloat>("", 90.0f);
    duration->set_range(0.1f, 3600.0f);
    duration->set_precision(2);
    duration->set_suffix(" s");
    duration->set_value(document_->timeline().duration());
    duration->set_on_change([this](float value) {
        if (!options_edit_active_) {
            if (std::fabs(value - document_->timeline().duration()) <= 1.0e-6f) return;
            begin_options_edit();
        }
        document_->timeline().set_duration(value);
        if (on_edited_) on_edited_();
    });
    duration->set_on_drag_end([this] { commit_options_edit(); });
    duration->set_on_commit([this](float, float) { commit_options_edit(); });
    duration_ = duration.get();
    bar->add(std::move(duration));

    auto fps = std::make_unique<ui::DragFloat>("", 70.0f);
    fps->set_range(1.0f, 240.0f);
    fps->set_precision(0);
    fps->set_suffix(" fps");
    fps->set_value(document_->timeline().fps());
    fps->set_on_change([this](float value) {
        if (!options_edit_active_) {
            if (std::fabs(value - document_->timeline().fps()) <= 1.0e-6f) return;
            begin_options_edit();
        }
        document_->timeline().set_fps(value);
        if (on_edited_) on_edited_();
    });
    fps->set_on_drag_end([this] { commit_options_edit(); });
    fps->set_on_commit([this](float, float) { commit_options_edit(); });
    fps_ = fps.get();
    bar->add(std::move(fps));

    auto loop = std::make_unique<ui::Checkbox>(
        "Loop", document_->timeline().loop(), [this](bool value) {
            model::TimelineOptions before = current_options();
            before.loop = !value;
            model::TimelineOptions after = current_options();
            after.loop = value;
            document_->push(
                std::make_unique<model::SetTimelineOptionsCommand>(before, after));
            if (status_) status_(value ? "loop on" : "loop off");
        });
    loop_ = loop.get();
    bar->add(std::move(loop));

    auto snap = std::make_unique<ui::Checkbox>("Snap", true, [this](bool value) {
        view_->set_snap(value);
    });
    snap_ = snap.get();
    bar->add(std::move(snap));

    // 工具条交给 pane：此时 pane 已构造 main 子项是 TimelineView
    if (pane_ != nullptr) pane_->set_header(std::move(bar), kToolbarHeight);
}

void TimelinePanel::bind(Document& document)
{
    view_->set_on_key_moved([this] {
        if (on_edited_) on_edited_();
        if (status_) status_("keyframe moved");
    });
    view_->set_on_changed([this] {
        if (on_edited_) on_edited_();
        if (status_) status_("timeline edited");
    });

    view_->set_on_move_begin([this] {
        move_transaction_ = document_->begin_transaction("move keyframes");
    });
    view_->set_on_move_cancel([this] {
        if (move_transaction_.active()) move_transaction_.rollback();
        if (status_) status_("keyframe move canceled");
    });
    view_->set_on_move_end([this](const std::vector<ui::KeyMove>& moves) {
        Document::Transaction transaction = std::move(move_transaction_);
        const auto& tracks = document_->timeline().tracks();
        std::vector<std::unique_ptr<model::Command>> children;
        for (const ui::KeyMove& move : moves) {
            if (move.track < 0 || move.track >= static_cast<int>(tracks.size())) continue;
            const auto& entry = tracks[static_cast<std::size_t>(move.track)];
            children.push_back(std::make_unique<model::MoveKeyCommand>(
                entry.node(), entry.property(), move.from, move.to));
        }
        if (children.empty()) {
            if (transaction.active()) transaction.rollback();
            return;
        }
        std::unique_ptr<model::Command> command = children.size() == 1
            ? std::move(children.front())
            : std::make_unique<model::CompoundCommand>(std::move(children));
        if (transaction.active()) transaction.commit(std::move(command));
        else document_->push(std::move(command));
        if (status_) status_("keyframe moved");
    });

    view_->set_on_remove_keys([this](const std::vector<ui::KeyRef>& refs) {
        const auto& tracks = document_->timeline().tracks();
        std::vector<std::unique_ptr<model::Command>> children;
        for (const ui::KeyRef& ref : refs) {
            if (ref.track < 0 || ref.track >= static_cast<int>(tracks.size())) continue;
            const auto& entry = tracks[static_cast<std::size_t>(ref.track)];
            children.push_back(
                std::make_unique<model::RemoveKeyCommand>(entry.node(), entry.property(), ref.time));
        }
        if (children.empty()) return;
        if (children.size() == 1) document_->push(std::move(children.front()));
        else document_->push(std::make_unique<model::CompoundCommand>(std::move(children)));
        view_->clear_selection();
        if (status_) status_("keyframe(s) removed");
    });

    view_->set_on_add_key([this](int track, float time) { add_key_at(track, time); });

    view_->set_on_cycle_easing(
        [this](int track, float time, model::Easing from, model::Easing to) {
            const auto& tracks = document_->timeline().tracks();
            if (track < 0 || track >= static_cast<int>(tracks.size())) return;
            const auto& entry = tracks[static_cast<std::size_t>(track)];
            document_->push(std::make_unique<model::SetKeyEasingCommand>(
                entry.node(), entry.property(), time, from, to));
            if (status_) status_("easing changed");
        });

    document.on_selection_changed([this] { view_->set_selected_node(document_->selected()); });
    document.on_model_changed([this] { sync_options(); });
    view_->set_selected_node(document.selected());
    sync_options();
}

void TimelinePanel::sync_options()
{
    if (!options_edit_active_) {
        if (duration_ != nullptr) duration_->set_value(document_->timeline().duration());
        if (fps_ != nullptr) fps_->set_value(document_->timeline().fps());
    }
    if (loop_ != nullptr) loop_->set_checked(document_->timeline().loop());
}

void TimelinePanel::begin_options_edit()
{
    if (options_edit_active_) return;
    options_before_ = current_options();
    options_transaction_ = document_->begin_transaction("timeline options");
    options_edit_active_ = options_transaction_.active();
}

void TimelinePanel::commit_options_edit()
{
    if (!options_edit_active_) return;
    options_edit_active_ = false;
    Document::Transaction transaction = std::move(options_transaction_);
    const model::TimelineOptions after = current_options();
    if (options_before_.duration == after.duration && options_before_.fps == after.fps
        && options_before_.loop == after.loop) {
        if (transaction.active()) transaction.rollback();
        return;
    }
    if (transaction.active()) {
        transaction.commit(std::make_unique<model::SetTimelineOptionsCommand>(options_before_, after));
    } else {
        push_options(options_before_);
    }
    if (status_) status_("timeline options changed");
}

void TimelinePanel::rollback_options_edit()
{
    if (!options_edit_active_) return;
    options_edit_active_ = false;
    Document::Transaction transaction = std::move(options_transaction_);
    if (transaction.active()) transaction.rollback();
}

model::TimelineOptions TimelinePanel::current_options() const
{
    return {document_->timeline().duration(), document_->timeline().fps(),
            document_->timeline().loop()};
}

void TimelinePanel::push_options(model::TimelineOptions before)
{
    model::TimelineOptions after = current_options();
    if (before.duration == after.duration && before.fps == after.fps && before.loop == after.loop) {
        return;
    }
    document_->push(std::make_unique<model::SetTimelineOptionsCommand>(before, after));
    if (status_) status_("timeline options changed");
}

void TimelinePanel::add_key_at(int track, float time)
{
    const auto& tracks = document_->timeline().tracks();
    if (track < 0 || track >= static_cast<int>(tracks.size())) return;
    const model::Track& entry = tracks[static_cast<std::size_t>(track)];
    if (entry.find_key(time) != nullptr) {
        if (status_) status_("keyframe already exists");
        return;
    }

    model::Keyframe key;
    key.time = time;
    key.value = entry.sample(time);
    document_->push(std::make_unique<model::AddKeyCommand>(entry.node(), entry.property(), key));
    if (status_) status_("keyframe added");
}

void TimelinePanel::add_key_for_selection()
{
    const scene::NodeId node = document_->selected();
    if (node == scene::kInvalidNode) {
        if (status_) status_("add key: no selection");
        return;
    }

    const float time = view_->time();
    std::vector<std::unique_ptr<model::Command>> children;
    for (const model::Track& track : document_->timeline().tracks()) {
        if (track.node() != node) continue;
        if (track.find_key(time) != nullptr) continue;
        model::Keyframe key;
        key.time = time;
        key.value = track.sample(time);
        children.push_back(
            std::make_unique<model::AddKeyCommand>(track.node(), track.property(), key));
    }

    if (children.empty()) {
        if (status_) status_("add key: no track or key exists");
        return;
    }
    if (children.size() == 1) document_->push(std::move(children.front()));
    else document_->push(std::make_unique<model::CompoundCommand>(std::move(children)));
    if (status_) status_("keyframe(s) added");
}

void TimelinePanel::delete_selected_keys()
{
    const std::vector<ui::KeyRef> refs = view_->selected_keys();
    if (refs.empty()) {
        if (status_) status_("delete key: no selection");
        return;
    }

    const auto& tracks = document_->timeline().tracks();
    std::vector<std::unique_ptr<model::Command>> children;
    for (const ui::KeyRef& ref : refs) {
        if (ref.track < 0 || ref.track >= static_cast<int>(tracks.size())) continue;
        const auto& entry = tracks[static_cast<std::size_t>(ref.track)];
        children.push_back(
            std::make_unique<model::RemoveKeyCommand>(entry.node(), entry.property(), ref.time));
    }
    if (children.empty()) return;
    if (children.size() == 1) document_->push(std::move(children.front()));
    else document_->push(std::make_unique<model::CompoundCommand>(std::move(children)));
    view_->clear_selection();
    if (status_) status_("keyframe(s) removed");
}

void TimelinePanel::set_time(float seconds)
{
    if (view_ != nullptr) view_->set_time(seconds);
}
} // namespace xel::editor
