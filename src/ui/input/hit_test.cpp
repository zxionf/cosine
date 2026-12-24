#include "ui/input/hit_test.hpp"

namespace xel::ui::input
{
namespace
{
bool collect(Node* widget, glm::vec2 pos, std::vector<Node*>& path)
{
    if (!widget || !widget->visible()) return false;

    // 子树级穿透：整个子孙都不可命中（纯展示浮层用）
    if (!widget->hit_test_subtree()) return false;

    // 容器可以裁剪子控件：超出范围的内容不可命中
    if (widget->clips_children() && !widget->bounds().contains(pos)) return false;

    path.push_back(widget);
    if (widget->hit_test_priority(pos)) return true;

    // layer 降序 → z 降序：大的先命中
    const std::vector<Node*> order = widget->layer_paint_order();
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        if (collect(*it, pos, path)) return true;
    }
    // 只在自己可命中时才返回自己
    if (widget->hit_testable() && widget->bounds().contains(pos)) return true;

    path.pop_back();
    return false;
}
} // namespace

std::vector<Node*> hit_path(Node* root, glm::vec2 pos)
{
    std::vector<Node*> path;
    collect(root, pos, path);
    return path;
}

bool contains(const Node* root, const Node* target)
{
    if (!root || !target) return false;
    if (root == target) return true;
    for (const auto& child : root->children()) {
        if (contains(child.get(), target)) return true;
    }
    return false;
}

Node* pointer_owner_at(Node* root, glm::vec2 pos)
{
    // 最深命中优先：被遮住的控件不参与 边缘热区自然先于内容子控件
    const auto path = hit_path(root, pos);
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        if ((*it)->cursor_at(pos) != CursorShape::Arrow) return *it;
    }
    return nullptr;
}
} // namespace xel::ui::input
