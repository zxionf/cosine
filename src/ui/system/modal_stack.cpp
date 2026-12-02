#include "ui/system/modal_stack.hpp"

#include "ui/input/hit_test.hpp"

#include <algorithm>

namespace xel::ui
{
namespace
{
// 树序第一个可聚焦的子孙控件（不含 root 自身）。
Node* first_focusable(Node* root)
{
    if (!root) return nullptr;
    for (Node* child : root->layer_paint_order()) {
        if (child->focusable()) return child;
        if (Node* found = first_focusable(child)) return found;
    }
    return nullptr;
}
} // namespace

void ModalStack::push(Node* window, bool with_scrim)
{
    if (window == nullptr || contains(window)) return;

    Frame frame;
    frame.window = window;
    // 记录打开前的焦点快照，pop 时恢复。
    frame.prev_focus = hooks_.get_focus ? hooks_.get_focus() : nullptr;

    if (with_scrim && hooks_.create_scrim) {
        Node* scrim = hooks_.create_scrim();
        if (scrim != nullptr) {
            frame.scrim = scrim;
            scrim->set_z_index(window->z_index() - 1);
        }
    }
    frames_.push_back(frame);

    // 初始焦点：焦点已在模态子树内则保留；否则 preferred_focus → 首个可聚焦 → 窗口自身。
    if (!hooks_.set_focus) return;
    Node* current = hooks_.get_focus ? hooks_.get_focus() : nullptr;
    if (current != nullptr && input::contains(window, current)) return;

    Node* target = window->preferred_focus();
    if (target == nullptr || !input::contains(window, target)) {
        target = first_focusable(window);
    }
    if (target == nullptr) target = window;
    hooks_.set_focus(target);
}

void ModalStack::pop(Node* window)
{
    const auto it = std::find_if(frames_.begin(), frames_.end(),
                                 [window](const Frame& f) { return f.window == window; });
    if (it == frames_.end()) return;

    Frame frame = *it;
    frames_.erase(it);
    if (frame.scrim != nullptr && hooks_.remove_node) hooks_.remove_node(frame.scrim);

    // 恢复焦点：快照仍在树中且不在被弹出子树内才恢复，否则清空。
    if (!hooks_.set_focus) return;
    const bool restorable = frame.prev_focus != nullptr && !input::contains(window, frame.prev_focus);
    hooks_.set_focus(restorable ? frame.prev_focus : nullptr);
}

bool ModalStack::contains(const Node* window) const
{
    return std::any_of(frames_.begin(), frames_.end(),
                       [window](const Frame& f) { return f.window == window; });
}

void ModalStack::tidy(const std::function<bool(const Node*)>& in_tree)
{
    std::size_t keep = 0;
    for (std::size_t i = 0; i < frames_.size(); ++i) {
        if (!in_tree(frames_[i].window)) {
            // 窗口已被容器直接销毁（未走 pop）：连它的遮罩一起清掉，
            // 否则界面会被一块透明遮罩永久挡住。
            if (frames_[i].scrim != nullptr && hooks_.remove_node) {
                hooks_.remove_node(frames_[i].scrim);
            }
            continue;
        }
        frames_[keep] = frames_[i];
        ++keep;
    }
    frames_.resize(keep);
    normalize_z();
}

void ModalStack::normalize_z()
{
    // 模态帧的 z 在 Modal 层内确定性分配：frame i → scrim 2i+1 / window 2i+2。
    // 这样 scrim 永远压在自己窗口之下、前一个模态窗口之上，嵌套模态不再靠插入顺序撞 z。
    for (std::size_t i = 0; i < frames_.size(); ++i) {
        if (frames_[i].scrim != nullptr) {
            frames_[i].scrim->set_z_index(static_cast<int>(2 * i + 1));
        }
        if (frames_[i].window != nullptr) {
            frames_[i].window->set_z_index(static_cast<int>(2 * i + 2));
        }
    }
}
} // namespace xel::ui
