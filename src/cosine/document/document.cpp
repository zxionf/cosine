#include "document.hpp"

#include "model/easing.hpp"
#include "model/evaluation.hpp"
#include "model/property.hpp"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace xel::editor
{
struct Document::TransactionState
{
    std::uint64_t id = 0;
    std::string name;
    model::Project snapshot;
    scene::NodeId selected_before = scene::kInvalidNode;
    bool dirty_before = false;
    std::vector<std::unique_ptr<model::Command>> pending;
};

namespace
{
namespace prop = model::prop;

bool scene_structure_equal(const scene::Scene& a, const scene::Scene& b)
{
    if (a.root() != b.root() || a.size() != b.size()) return false;
    for (const auto& [id, node] : a.nodes()) {
        const scene::Node* other = b.find(id);
        if (other == nullptr) return false;
        if (node.name != other->name || node.parent != other->parent || node.type != other->type
            || node.children != other->children) {
            return false;
        }
    }
    return true;
}
} // namespace

namespace
{
namespace prop = model::prop;

// 演示内容：一个 Group 下放卡片与标题 并给卡片一条位移动画
scene::NodeId build_demo(model::Project& project)
{
    auto& scene = project.scene;

    const auto group = scene.create(scene::NodeType::Group, "Stage");
    if (auto* node = scene.find(group)) node->transform.position = {0.0f, 0.0f};

    const auto card = scene.create(scene::NodeType::Shape, "Card");
    scene.set_parent(card, group);
    if (auto* node = scene.find(card)) {
        node->transform.position = {120.0f, 150.0f};
        node->size = {180.0f, 110.0f};
        node->color = {0.95f, 0.55f, 0.35f, 1.0f};
    }

    const auto title = scene.create(scene::NodeType::Text, "Title");
    scene.set_parent(title, group);
    if (auto* node = scene.find(title)) {
        node->transform.position = {120.0f, 70.0f};
        node->text = "Hello cosine";
        node->text_size = 30.0f;
        node->color = {0.90f, 0.93f, 0.98f, 1.0f};
    }

    auto& track = project.timeline.add_track(card, prop::Position);
    track.add_key({0.0f, glm::vec2{120.0f, 150.0f}, model::Easing::Linear});
    track.add_key({2.0f, glm::vec2{420.0f, 150.0f}, model::Easing::EaseInOut});
    project.timeline.set_duration(2.0f);
    project.timeline.set_loop(true);
    return card;
}
} // namespace

Document::Document()
{
    demo_card_ = build_demo(project_);
    selected_ = demo_card_;
    selection_ = {demo_card_};
    project_.selected_node = selected_;
    evaluated_scene_ = project_.scene;
    player_ = std::make_unique<model::Player>(evaluated_scene_, project_.timeline);
    player_->play();
    refresh_evaluation();
}

Document::~Document() = default;

Document::Transaction::Transaction(Transaction&& other) noexcept
: document_(other.document_), id_(other.id_)
{
    other.release();
}

Document::Transaction& Document::Transaction::operator=(Transaction&& other) noexcept
{
    if (this != &other) {
        rollback();
        document_ = other.document_;
        id_ = other.id_;
        other.release();
    }
    return *this;
}

Document::Transaction::~Transaction()
{
    rollback();
}

bool Document::Transaction::active() const
{
    return document_ != nullptr && document_->in_transaction();
}

bool Document::Transaction::commit(std::unique_ptr<model::Command> command)
{
    if (!active()) return false;
    Document* document = document_;
    const std::uint64_t id = id_;
    release();
    return document->commit_transaction(id, std::move(command));
}

void Document::Transaction::rollback()
{
    if (!active()) return;
    Document* document = document_;
    const std::uint64_t id = id_;
    release();
    document->rollback_transaction(id);
}

Document::Transaction Document::begin_transaction(std::string name)
{
    if (transaction_ != nullptr) return {};
    auto state = std::make_unique<TransactionState>();
    state->id = next_transaction_id_++;
    state->name = std::move(name);
    state->snapshot = project_;
    state->selected_before = selected_;
    state->dirty_before = dirty_;
    const std::uint64_t id = state->id;
    transaction_ = std::move(state);
    return Transaction(this, id);
}

bool Document::commit_transaction(std::uint64_t id, std::unique_ptr<model::Command> command)
{
    if (transaction_ == nullptr || transaction_->id != id) return false;
    std::unique_ptr<TransactionState> state = std::move(transaction_);

    if (command != nullptr) state->pending.push_back(std::move(command));
    std::unique_ptr<model::Command> combined;
    if (state->pending.empty()) {
        const bool structural = !scene_structure_equal(state->snapshot.scene, project_.scene);
        combined = std::make_unique<model::ProjectSnapshotCommand>(
            state->name, std::move(state->snapshot), project_, structural);
    } else if (state->pending.size() == 1) {
        combined = std::move(state->pending.front());
    } else {
        combined = std::make_unique<model::CompoundCommand>(std::move(state->pending));
    }

    const bool structural = combined->changes_structure();
    stack_.push(std::move(combined), project_);
    refresh_evaluation();
    dirty_ = true;
    const bool selection_changed = validate_selection();
    project_.selected_node = selected_;
    if (structural) notify(structure_hooks_);
    notify(model_hooks_);
    if (selection_changed) notify(selection_hooks_);
    return true;
}

void Document::rollback_transaction(std::uint64_t id)
{
    if (transaction_ == nullptr || transaction_->id != id) return;
    std::unique_ptr<TransactionState> state = std::move(transaction_);
    const bool structural = !scene_structure_equal(state->snapshot.scene, project_.scene);
    const scene::NodeId previous_selected = selected_;
    project_ = std::move(state->snapshot);
    selected_ = state->selected_before;
    if (selected_ != scene::kInvalidNode && project_.scene.find(selected_) == nullptr) {
        selected_ = scene::kInvalidNode;
    }
    project_.selected_node = selected_;
    dirty_ = state->dirty_before;
    refresh_evaluation();
    if (structural) notify(structure_hooks_);
    notify(model_hooks_);
    if (selected_ != previous_selected) notify(selection_hooks_);
}

bool Document::push(std::unique_ptr<model::Command> command)
{
    if (command == nullptr) return false;
    if (transaction_ != nullptr) {
        // 事务内的命令先应用并记入待提交列表 通知与撤销栈延迟到 commit
        command->apply(project_);
        transaction_->pending.push_back(std::move(command));
        refresh_evaluation();
        return true;
    }
    const bool structural = command->changes_structure();
    stack_.push(std::move(command), project_);
    refresh_evaluation();
    dirty_ = true;
    const bool selection_changed = validate_selection();
    project_.selected_node = selected_;
    if (structural) notify(structure_hooks_);
    notify(model_hooks_);
    if (selection_changed) notify(selection_hooks_);
    return true;
}

bool Document::undo()
{
    if (transaction_ != nullptr) rollback_transaction(transaction_->id);
    bool structural = false;
    if (!stack_.undo(project_, &structural)) return false;
    refresh_evaluation();
    dirty_ = true;
    const bool selection_changed = validate_selection();
    project_.selected_node = selected_;
    if (structural) notify(structure_hooks_);
    notify(model_hooks_);
    if (selection_changed) notify(selection_hooks_);
    return true;
}

bool Document::redo()
{
    if (transaction_ != nullptr) rollback_transaction(transaction_->id);
    bool structural = false;
    if (!stack_.redo(project_, &structural)) return false;
    refresh_evaluation();
    dirty_ = true;
    const bool selection_changed = validate_selection();
    project_.selected_node = selected_;
    if (structural) notify(structure_hooks_);
    notify(model_hooks_);
    if (selection_changed) notify(selection_hooks_);
    return true;
}

void Document::refresh_evaluation()
{
    evaluated_scene_ = project_.scene;
    if (player_ != nullptr) {
        project_.timeline.apply(evaluated_scene_, player_->time());
    }
}

std::optional<model::PropertyValue> Document::evaluated_property(
    scene::NodeId node, model::PropertyId property) const
{
    return evaluated_scene_.get_property(node, property);
}

bool Document::property_animated(scene::NodeId node, model::PropertyId property) const
{
    return model::property_animated(project_.timeline, node, property);
}

void Document::preview_property(scene::NodeId node, model::PropertyId property,
                                const model::PropertyValue& value, float time)
{
    if (project_.scene.find(node) == nullptr) return;
    if (property_animated(node, property)) {
        model::Track* track = project_.timeline.find_track(node, property);
        model::Keyframe key;
        key.time = time;
        key.value = value;
        if (track != nullptr) {
            if (const model::Keyframe* existing = track->find_key(time)) {
                key.easing = existing->easing;
                key.custom = existing->custom;
            }
        }
        if (track == nullptr) track = &project_.timeline.ensure_track(node, property);
        track->set_key(std::move(key));
    } else {
        project_.scene.set_property(node, property, value);
    }
    refresh_evaluation();
}

void Document::tick(float dt)
{
    if (player_ == nullptr) return;
    const float before = player_->time();
    player_->tick(dt);
    if (player_->time() != before) notify(model_hooks_);
}

void Document::seek(float time)
{
    if (player_ == nullptr) return;
    player_->seek(time);
    notify(model_hooks_);
}

bool Document::validate_selection()
{
    std::vector<scene::NodeId> filtered;
    bool changed = false;
    for (scene::NodeId id : selection_) {
        if (id == scene::kInvalidNode || project_.scene.find(id) == nullptr
            || std::find(filtered.begin(), filtered.end(), id) != filtered.end()) {
            changed = true;
            continue;
        }
        filtered.push_back(id);
    }
    selection_ = std::move(filtered);
    if (selected_ != scene::kInvalidNode && project_.scene.find(selected_) == nullptr) {
        selected_ = selection_.empty() ? scene::kInvalidNode : selection_.back();
        changed = true;
    }
    if (selected_ != scene::kInvalidNode && !is_selected(selected_)) {
        selection_.push_back(selected_);
        changed = true;
    }
    if (selected_ == scene::kInvalidNode && !selection_.empty()) {
        selected_ = selection_.back();
        changed = true;
    }
    project_.selected_node = selected_;
    return changed;
}

bool Document::is_selected(scene::NodeId id) const
{
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}

void Document::select(scene::NodeId id, bool additive)
{
    if (id != scene::kInvalidNode && project_.scene.find(id) == nullptr) id = scene::kInvalidNode;
    if (!additive) {
        project_.selected_node = id;
        if (id == selected_ && selection_.size() <= 1
            && (selection_.empty() || selection_.front() == id)) {
            return;
        }
        selection_.clear();
        if (id != scene::kInvalidNode) selection_.push_back(id);
        selected_ = id;
        notify(selection_hooks_);
        return;
    }
    if (id == scene::kInvalidNode) return;
    const auto it = std::find(selection_.begin(), selection_.end(), id);
    if (it != selection_.end()) {
        selection_.erase(it);
        if (selected_ == id) selected_ = selection_.empty() ? scene::kInvalidNode : selection_.back();
    } else {
        selection_.push_back(id);
        selected_ = id;
    }
    project_.selected_node = selected_;
    notify(selection_hooks_);
}

void Document::set_selection(std::vector<scene::NodeId> ids)
{
    std::vector<scene::NodeId> filtered;
    for (scene::NodeId id : ids) {
        if (id == scene::kInvalidNode || project_.scene.find(id) == nullptr) continue;
        if (std::find(filtered.begin(), filtered.end(), id) != filtered.end()) continue;
        filtered.push_back(id);
    }
    const scene::NodeId primary = filtered.empty() ? scene::kInvalidNode : filtered.back();
    if (filtered == selection_ && primary == selected_) return;
    selection_ = std::move(filtered);
    selected_ = primary;
    project_.selected_node = selected_;
    notify(selection_hooks_);
}

std::string Document::display_name() const
{
    if (path_.empty()) return "untitled";
    return std::filesystem::path(path_).filename().string();
}

model::ProjectSettings& Document::project_settings()
{
    return project_.settings;
}

const model::ProjectSettings& Document::project_settings() const
{
    return project_.settings;
}

void Document::set_project_settings(model::ProjectSettings settings)
{
    project_.settings = settings;
    touch();
}

void Document::set_canvas_size(glm::vec2 size)
{
    const glm::vec2 clamped{std::max(16.0f, size.x), std::max(16.0f, size.y)};
    if (clamped == project_.settings.canvas) return;
    project_.settings.canvas = clamped;
    touch();
}

void Document::reset()
{
    if (transaction_ != nullptr) rollback_transaction(transaction_->id);
    project_ = model::Project{};
    stack_.clear();
    path_.clear();
    project_.selected_node = scene::kInvalidNode;
    selected_ = scene::kInvalidNode;
    selection_.clear();
    demo_card_ = scene::kInvalidNode;
    dirty_ = false;
    evaluated_scene_ = project_.scene;
    if (player_ == nullptr) {
        player_ = std::make_unique<model::Player>(evaluated_scene_, project_.timeline);
    }
    player_->seek(0.0f);
    player_->play();
    refresh_evaluation();
    notify(structure_hooks_);
    notify(model_hooks_);
    notify(selection_hooks_);
}

void Document::reset_demo()
{
    if (transaction_ != nullptr) rollback_transaction(transaction_->id);
    project_ = model::Project{};
    stack_.clear();
    path_.clear();
    demo_card_ = build_demo(project_);
    selected_ = demo_card_;
    selection_.clear();
    if (selected_ != scene::kInvalidNode) selection_.push_back(selected_);
    project_.selected_node = selected_;
    dirty_ = false;
    evaluated_scene_ = project_.scene;
    if (player_ == nullptr) {
        player_ = std::make_unique<model::Player>(evaluated_scene_, project_.timeline);
    }
    player_->seek(0.0f);
    player_->play();
    refresh_evaluation();
    notify(structure_hooks_);
    notify(model_hooks_);
    notify(selection_hooks_);
}

void Document::adopt(model::Project project, std::string path)
{
    if (transaction_ != nullptr) rollback_transaction(transaction_->id);
    project_ = std::move(project);
    stack_.clear();
    path_ = std::move(path);
    if (project_.selected_node != scene::kInvalidNode &&
        project_.scene.find(project_.selected_node) == nullptr) {
        project_.selected_node = scene::kInvalidNode;
    }
    selected_ = project_.selected_node;
    selection_.clear();
    if (selected_ != scene::kInvalidNode) selection_.push_back(selected_);
    demo_card_ = scene::kInvalidNode;
    dirty_ = false;
    evaluated_scene_ = project_.scene;
    if (player_ == nullptr) {
        player_ = std::make_unique<model::Player>(evaluated_scene_, project_.timeline);
    }
    player_->seek(0.0f);
    refresh_evaluation();
    notify(structure_hooks_);
    notify(model_hooks_);
    notify(selection_hooks_);
}

void Document::touch()
{
    dirty_ = true;
    notify(model_hooks_);
}

void Document::touch_structure()
{
    dirty_ = true;
    notify(structure_hooks_);
    notify(model_hooks_);
}

void Document::notify(const std::vector<Hook>& hooks)
{
    // 拷贝一份：回调里可能继续注册/触发 直接遍历原容器不安全
    const std::vector<Hook> snapshot = hooks;
    for (const Hook& hook : snapshot) {
        if (hook) hook();
    }
}

std::vector<int> Document::path_of(scene::NodeId id) const
{
    std::vector<int> path;
    const scene::NodeId root = project_.scene.root();
    if (root == scene::kInvalidNode || id == scene::kInvalidNode) return path;

    path.push_back(0);
    scene::NodeId current = root;
    while (current != id) {
        const scene::Node* node = project_.scene.find(current);
        if (node == nullptr) return {};
        bool stepped = false;
        for (std::size_t i = 0; i < node->children.size(); ++i) {
            if (!subtree_contains(node->children[i], id)) continue;
            path.push_back(static_cast<int>(i));
            current = node->children[i];
            stepped = true;
            break;
        }
        if (!stepped) return {};
    }
    return path;
}

bool Document::subtree_contains(scene::NodeId node, scene::NodeId target) const
{
    if (node == target) return true;
    const scene::Node* source = project_.scene.find(node);
    if (source == nullptr) return false;
    for (const scene::NodeId child : source->children) {
        if (subtree_contains(child, target)) return true;
    }
    return false;
}
} // namespace xel::editor
