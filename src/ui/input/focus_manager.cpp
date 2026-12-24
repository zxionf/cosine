#include "ui/input/focus_manager.hpp"

#include <algorithm>
#include <functional>

namespace xel::ui::input
{
namespace
{
void update_focus_within(Node* node, bool focused)
{
    if (node == nullptr) return;
    for (Node* parent = node->parent(); parent != nullptr; parent = parent->parent()) {
        parent->set_focus_within(focused);
    }
}
} // namespace

void FocusManager::set(Node* node)
{
    if (focused_.node == node) return;
    if (focused_.valid()) {
        update_focus_within(focused_.node, false);
        focused_->on_focus_lost();
    }
    focused_ = node;
    if (focused_.valid()) {
        focused_->on_focus_gained();
        update_focus_within(focused_.node, true);
    }
}

void FocusManager::prune(const std::function<bool(const Node*)>& in_tree)
{
    if (!focused_.node) return;
    if (!focused_.valid()) {
        update_focus_within(focused_.node, false);
        focused_.clear();
        return;
    }
    if (!in_tree(focused_.node)) {
        update_focus_within(focused_.node, false);
        focused_->on_focus_lost();
        focused_.clear();
    }
}

void FocusManager::collect_focusable(Node* node, std::vector<Node*>& out)
{
    if (!node || !node->visible()) return;
    if (node->focusable()) out.push_back(node);
    // 统一按 layer 升序 → z 升序收集 Tab 顺序
    for (Node* child : node->layer_paint_order()) collect_focusable(child, out);
}

void FocusManager::next(Node* root, Node* scope, bool backwards)
{
    // 先按树序收集全部可聚焦控件（含 tab_order < 0 的） 用于定位起点
    std::vector<Node*> ordered;
    collect_focusable(scope != nullptr ? scope : root, ordered);
    if (ordered.empty()) return;

    struct Entry
    {
        Node* node = nullptr;
        std::size_t tree_index = 0;
    };

    std::vector<Entry> tabbable;
    tabbable.reserve(ordered.size());
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        if (ordered[i]->tab_order() >= 0) tabbable.push_back({ordered[i], i});
    }
    if (tabbable.empty()) return;

    // 显式 order 整体排在「按树序」之前；同值或未设时保持树序
    std::stable_sort(tabbable.begin(), tabbable.end(), [](const Entry& a, const Entry& b) {
        const int ao = a.node->tab_order() > 0 ? a.node->tab_order() : kAutoTabOrder;
        const int bo = b.node->tab_order() > 0 ? b.node->tab_order() : kAutoTabOrder;
        return ao < bo;
    });

    auto position_of = [&](Node* node) -> std::size_t {
        for (std::size_t i = 0; i < tabbable.size(); ++i) {
            if (tabbable[i].node == node) return i;
        }
        return tabbable.size(); // 不在 Tab 序列中
    };

    std::size_t index = 0;
    const std::size_t current = position_of(focused_.node);
    if (current < tabbable.size()) {
        index = backwards ? (current + tabbable.size() - 1) % tabbable.size()
                          : (current + 1) % tabbable.size();
    } else if (focused_.node != nullptr) {
        // 焦点在 tab_order < 0 的控件上（如 RadioGroup 内被点击的 Radio）：
        // 按树序找其后第一个可 Tab 的目标 循环回绕
        std::size_t start = ordered.size();
        for (std::size_t i = 0; i < ordered.size(); ++i) {
            if (ordered[i] == focused_.node) {
                start = i;
                break;
            }
        }

        if (start == ordered.size()) {
            index = backwards ? tabbable.size() - 1 : 0;
        } else {
            std::size_t best = tabbable.size();
            for (std::size_t i = 0; i < tabbable.size(); ++i) {
                const std::size_t tree_index = tabbable[i].tree_index;
                const bool candidate = backwards ? tree_index < start : tree_index > start;
                if (!candidate) continue;
                if (best == tabbable.size() ||
                    (backwards ? tree_index > tabbable[best].tree_index
                               : tree_index < tabbable[best].tree_index)) {
                    best = i;
                }
            }
            index = best == tabbable.size() ? (backwards ? tabbable.size() - 1 : 0) : best;
        }
    } else {
        index = backwards ? tabbable.size() - 1 : 0;
    }

    set(tabbable[index].node);
}
} // namespace xel::ui::input
