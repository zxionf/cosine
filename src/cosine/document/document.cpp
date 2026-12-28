#include "document.hpp"

#include "model/easing.hpp"
#include "model/property.hpp"

#include <algorithm>
#include <filesystem>

namespace xel::editor
{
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
    project_.selected_node = selected_;
    player_ = std::make_unique<model::Player>(project_.scene, project_.timeline);
    player_->play();
}

Document::~Document() = default;

bool Document::push(std::unique_ptr<model::Command> command)
{
    if (command == nullptr) return false;
    stack_.push(std::move(command), project_);
    touch();
    return true;
}

bool Document::undo()
{
    if (!stack_.undo(project_)) return false;
    touch();
    return true;
}

bool Document::redo()
{
    if (!stack_.redo(project_)) return false;
    touch();
    return true;
}

void Document::select(scene::NodeId id)
{
    if (id != scene::kInvalidNode && project_.scene.find(id) == nullptr) id = scene::kInvalidNode;
    project_.selected_node = id;
    if (id == selected_) return;
    selected_ = id;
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
    project_ = model::Project{};
    stack_.clear();
    path_.clear();
    project_.selected_node = scene::kInvalidNode;
    selected_ = scene::kInvalidNode;
    demo_card_ = scene::kInvalidNode;
    dirty_ = false;
    if (player_ == nullptr) {
        player_ = std::make_unique<model::Player>(project_.scene, project_.timeline);
    }
    player_->seek(0.0f);
    player_->play();
    notify(structure_hooks_);
    notify(model_hooks_);
    notify(selection_hooks_);
}

void Document::adopt(model::Project project, std::string path)
{
    project_ = std::move(project);
    stack_.clear();
    path_ = std::move(path);
    if (project_.selected_node != scene::kInvalidNode &&
        project_.scene.find(project_.selected_node) == nullptr) {
        project_.selected_node = scene::kInvalidNode;
    }
    selected_ = project_.selected_node;
    demo_card_ = scene::kInvalidNode;
    dirty_ = false;
    if (player_ == nullptr) {
        player_ = std::make_unique<model::Player>(project_.scene, project_.timeline);
    }
    player_->seek(0.0f);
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
