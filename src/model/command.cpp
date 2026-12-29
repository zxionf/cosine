#include "command.hpp"

#include <utility>

namespace xel::model
{
CommandStack::CommandStack(std::size_t limit) : limit_(limit == 0 ? 1 : limit) {}

void CommandStack::push(std::unique_ptr<Command> command, Project& project)
{
    if (!command) return;
    command->apply(project);
    undo_.push_back(std::move(command));
    redo_.clear();
    while (undo_.size() > limit_) undo_.erase(undo_.begin());
}

bool CommandStack::undo(Project& project, bool* structure_changed)
{
    if (undo_.empty()) return false;
    std::unique_ptr<Command> command = std::move(undo_.back());
    undo_.pop_back();
    command->revert(project);
    if (structure_changed != nullptr) *structure_changed = command->changes_structure();
    redo_.push_back(std::move(command));
    return true;
}

bool CommandStack::redo(Project& project, bool* structure_changed)
{
    if (redo_.empty()) return false;
    std::unique_ptr<Command> command = std::move(redo_.back());
    redo_.pop_back();
    command->apply(project);
    if (structure_changed != nullptr) *structure_changed = command->changes_structure();
    undo_.push_back(std::move(command));
    return true;
}

void CommandStack::clear()
{
    undo_.clear();
    redo_.clear();
}

void SetPropertyCommand::apply(Project& project)
{
    if (!has_before_) {
        if (auto current = project.scene.get_property(node_, property_)) {
            before_ = std::move(*current);
        } else {
            // 属性此前不存在：撤销时写回 after 等价于「无变化」
            // 因为 set_property 对不支持的类型会直接返回 false
            before_ = after_;
        }
        has_before_ = true;
    }
    project.scene.set_property(node_, property_, after_);
}

void SetPropertyCommand::revert(Project& project)
{
    if (has_before_) project.scene.set_property(node_, property_, before_);
}

void AddNodeCommand::apply(Project& project)
{
    scene::NodeId id = node_.id;
    if (id == scene::kInvalidNode) {
        id = project.scene.create(node_.type, node_.name);
        if (id == scene::kInvalidNode) return;
        node_.id = id;
    } else {
        scene::Node copy = node_;
        copy.children.clear(); // 子节点由后续命令添加
        if (project.scene.insert(std::move(copy)) == scene::kInvalidNode) return;
    }

    // 用快照覆盖 create/insert 产生的默认字段 但保留 id、parent 与已有子节点
    if (auto* target = project.scene.find(id)) {
        const scene::NodeId keep_id = target->id;
        const scene::NodeId keep_parent = target->parent;
        const std::vector<scene::NodeId> keep_children = target->children;
        *target = node_;
        target->id = keep_id;
        target->parent = keep_parent;
        target->children = keep_children;
    }

    if (node_.parent != scene::kInvalidNode) {
        project.scene.set_parent(id, node_.parent);
    }
}

void AddNodeCommand::revert(Project& project)
{
    if (node_.id != scene::kInvalidNode) project.scene.destroy(node_.id);
}

void RemoveNodeCommand::apply(Project& project)
{
    if (!captured_) {
        const scene::Node* node = project.scene.find(node_);
        if (node == nullptr) return;

        parent_ = node->parent;
        // 深度优先、父在前收集子树
        std::vector<scene::NodeId> stack{node_};
        while (!stack.empty()) {
            const scene::NodeId current = stack.back();
            stack.pop_back();
            const scene::Node* found = project.scene.find(current);
            if (found == nullptr) continue;
            snapshot_.push_back(*found);
            for (auto it = found->children.rbegin(); it != found->children.rend(); ++it) {
                stack.push_back(*it);
            }
        }
        captured_ = true;
    }
    project.scene.destroy(node_);
}

void RemoveNodeCommand::revert(Project& project)
{
    if (!captured_) return;

    // 两遍：先按 id 插入（子节点列表先清空） 再恢复层级
    for (const scene::Node& node : snapshot_) {
        scene::Node copy = node;
        copy.children.clear();
        project.scene.insert(std::move(copy));
    }
    for (const scene::Node& node : snapshot_) {
        if (auto* target = project.scene.find(node.id)) target->children = node.children;
    }
    for (const scene::Node& node : snapshot_) {
        for (const scene::NodeId child : node.children) {
            if (auto* target = project.scene.find(child)) target->parent = node.id;
        }
    }

    if (parent_ != scene::kInvalidNode) project.scene.set_parent(node_, parent_);
}

void SetNodeColorCommand::apply(Project& project)
{
    if (auto* node = project.scene.find(node_)) node->color = after_;
}

void SetNodeColorCommand::revert(Project& project)
{
    if (auto* node = project.scene.find(node_)) node->color = before_;
}

void MoveKeyCommand::apply(Project& project)
{
    if (auto* track = project.timeline.find_track(node_, property_)) {
        track->set_key_time(from_, to_);
    }
}

void MoveKeyCommand::revert(Project& project)
{
    if (auto* track = project.timeline.find_track(node_, property_)) {
        track->set_key_time(to_, from_);
    }
}

void SetKeyEasingCommand::apply(Project& project)
{
    if (auto* track = project.timeline.find_track(node_, property_)) {
        if (auto* key = track->find_key(time_)) key->easing = to_;
    }
}

void SetKeyEasingCommand::revert(Project& project)
{
    if (auto* track = project.timeline.find_track(node_, property_)) {
        if (auto* key = track->find_key(time_)) key->easing = from_;
    }
}

void AddKeyCommand::apply(Project& project)
{
    project.timeline.ensure_track(node_, property_).add_key(key_);
}

void AddKeyCommand::revert(Project& project)
{
    Track* track = project.timeline.find_track(node_, property_);
    if (track == nullptr) return;
    track->remove_key(key_.time);
    if (track->keys().empty()) project.timeline.remove_track(node_, property_);
}

void RemoveKeyCommand::apply(Project& project)
{
    Track* track = project.timeline.find_track(node_, property_);
    if (track == nullptr) return;

    if (!has_captured_) {
        for (const Keyframe& key : track->keys()) {
            if (key.time == time_) {
                captured_ = key;
                has_captured_ = true;
                break;
            }
        }
    }

    track->remove_key(time_);
    if (track->keys().empty()) project.timeline.remove_track(node_, property_);
}

void RemoveKeyCommand::revert(Project& project)
{
    if (!has_captured_) return;
    project.timeline.ensure_track(node_, property_).add_key(captured_);
}

void RenameNodeCommand::apply(Project& project)
{
    auto* node = project.scene.find(node_);
    if (node == nullptr) return;
    if (!captured_) {
        before_ = node->name;
        captured_ = true;
    }
    node->name = after_;
}

void RenameNodeCommand::revert(Project& project)
{
    if (!captured_) return;
    if (auto* node = project.scene.find(node_)) node->name = before_;
}

void SetNodeTextCommand::apply(Project& project)
{
    auto* node = project.scene.find(node_);
    if (node == nullptr) return;
    if (!captured_) {
        before_ = node->text;
        captured_ = true;
    }
    node->text = after_;
}

void SetNodeTextCommand::revert(Project& project)
{
    if (!captured_) return;
    if (auto* node = project.scene.find(node_)) node->text = before_;
}

void SetNodeFlagCommand::apply(Project& project)
{
    auto* node = project.scene.find(node_);
    if (node == nullptr) return;
    if (!captured_) {
        before_ = read_ ? read_(*node) : false;
        captured_ = true;
    }
    if (write_) write_(*node, after_);
}

void SetNodeFlagCommand::revert(Project& project)
{
    if (!captured_) return;
    if (auto* node = project.scene.find(node_)) {
        if (write_) write_(*node, before_);
    }
}

void SetNodeImageCommand::apply(Project& project)
{
    auto* node = project.scene.find(node_);
    if (node == nullptr) return;
    if (!before_.has_value()) {
        before_ = Before{node->type, node->texture_path, node->texture_resource,
                         node->texture_id, node->color};
    }
    node->type = scene::NodeType::Image;
    node->texture_path = path_;
    node->texture_resource = texture_resource_;
    node->texture_id = texture_id_;
    // 图片默认不叠色 否则默认 color 会把画面压暗
    node->color = glm::vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

void SetNodeImageCommand::revert(Project& project)
{
    if (!before_.has_value()) return;
    auto* node = project.scene.find(node_);
    if (node == nullptr) return;
    node->type = before_->type;
    node->texture_path = before_->path;
    node->texture_resource = before_->texture_resource;
    node->texture_id = before_->texture_id;
    node->color = before_->color;
}

void SetProjectSettingsCommand::apply(Project& project)
{
    if (!captured_) {
        before_ = project.settings;
        captured_ = true;
    }
    project.settings = after_;
}

void SetProjectSettingsCommand::revert(Project& project)
{
    if (!captured_) return;
    project.settings = before_;
}

void SetTimelineOptionsCommand::apply(Project& project)
{
    Timeline& timeline = project.timeline;
    if (!captured_) {
        before_ = TimelineOptions{timeline.duration(), timeline.fps(), timeline.loop()};
        captured_ = true;
    }
    timeline.set_duration(after_.duration);
    timeline.set_fps(after_.fps);
    timeline.set_loop(after_.loop);
}

void SetTimelineOptionsCommand::revert(Project& project)
{
    if (!captured_) return;
    Timeline& timeline = project.timeline;
    timeline.set_duration(before_.duration);
    timeline.set_fps(before_.fps);
    timeline.set_loop(before_.loop);
}

void SetKeyValueCommand::apply(Project& project)
{
    if (!captured_) {
        Track* existing = project.timeline.find_track(node_, property_);
        had_track_ = existing != nullptr;
        if (existing != nullptr) {
            if (const Keyframe* key = existing->find_key(after_.time)) before_ = *key;
        }
        captured_ = true;
    }
    Track& track = project.timeline.ensure_track(node_, property_);
    track.set_key(after_);
}

void SetKeyValueCommand::revert(Project& project)
{
    if (!captured_) return;
    Track* track = project.timeline.find_track(node_, property_);
    if (track == nullptr) return;
    if (before_.has_value()) {
        track->set_key(*before_);
        return;
    }
    track->remove_key(after_.time);
    if (track->keys().empty() && !had_track_) {
        project.timeline.remove_track(node_, property_);
    }
}

void CompoundCommand::apply(Project& project)
{
    for (auto& child : children_) child->apply(project);
}

void CompoundCommand::revert(Project& project)
{
    // 逆序回滚：后应用的要先撤销
    for (auto it = children_.rbegin(); it != children_.rend(); ++it) (*it)->revert(project);
}
} // namespace xel::model
