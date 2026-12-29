#include "ui/input/event_router.hpp"

#include "ui/input/hit_test.hpp"
#include "ui/system/root.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>

namespace xel::ui::input
{
namespace
{
template <typename Fn>
bool bubble_to_root(Node* target, Fn&& fn)
{
    for (Node* node = target; node != nullptr; node = node->parent()) {
        if (fn(node)) return true;
    }
    return false;
}
} // namespace

void EventRouter::set_focus(Node* node)
{
    focus_.set(node);
}

void EventRouter::focus_next(bool backwards)
{
    // 模态时 Tab 只在最上层模态窗口内循环
    Node* scope = root_ != nullptr ? root_->modal_top() : nullptr;
    focus_.next(root_, scope, backwards);
}

void EventRouter::prune()
{
    // 两种失效路径：
    // 1) 控件已被容器直接销毁（令牌过期）——不能再调用任何虚函数；
    // 2) 控件还在 但已从树上移除（如 overlay 被移除 layout 时才销毁）——
    //    先通知 leave/lost 再清理目标
    auto in_tree = [this](const Node* node) {
        // 调用前 Target 令牌已确认存活：沿 parent 链判定 O(depth)
        return node != nullptr && is_in_tree(root_, node);
    };

    // 隐藏子树里的焦点必须释放 否则 Section 折叠 / TabView 换页后
    // 键盘事件仍会送给看不见的控件
    auto focusable_now = [&in_tree](const Node* node) {
        if (!in_tree(node)) return false;
        for (const Node* current = node; current != nullptr; current = current->parent()) {
            if (!current->visible()) return false;
        }
        return true;
    };

    if (hovered_.node) {
        if (!hovered_.valid()) {
            hovered_.clear();
        } else if (!in_tree(hovered_.node)) {
            hovered_->set_hovered(false);
            raise(hovered_, Event::pointer(Event::Kind::MouseLeave, pointer_pos_));
            hovered_.clear();
        }
    }

    if (press_.pressed() && (!press_.pressed().valid() || !in_tree(press_.pressed()))) {
        press_.clear();
    }

    // 捕获者失效就释放 否则键盘会被一个已摘除的浮层吸走
    if (key_capture_.node && (!key_capture_.valid() || !in_tree(key_capture_.node))) {
        key_capture_.clear();
    }

    focus_.prune(focusable_now);
}

void EventRouter::update()
{
    update_long_press();
}

std::vector<Node*> EventRouter::hit_path(glm::vec2 pos) const
{
    return input::hit_path(root_, pos);
}

Node* EventRouter::pointer_owner_at(glm::vec2 pos) const
{
    return input::pointer_owner_at(root_, pos);
}

bool EventRouter::raise(Node* target, Event event) const
{
    if (target == nullptr) return false;
    // 派发统一走 on_event（Event 带 phase / consumed） 冒泡遇到 consumed 即停
    return bubble_to_root(target, [&](Node* node) {
        event.phase = node == target ? Event::Phase::Target : Event::Phase::Bubble;
        return node->on_event(event) || event.consumed;
    });
}

void EventRouter::update_resize_cursor(glm::vec2 pos, const std::vector<Node*>& path)
{
    CursorShape shape = CursorShape::Arrow;
    for (auto it = path.rbegin(); it != path.rend(); ++it) {
        const CursorShape candidate = (*it)->cursor_at(pos);
        if (candidate != CursorShape::Arrow) {
            shape = candidate;
            break;
        }
    }
    if (!hooks_.set_cursor) return;
    if (cursor_initialized_ && shape == last_cursor_) return;
    cursor_initialized_ = true;
    last_cursor_ = shape;
    hooks_.set_cursor(shape);
}

void EventRouter::dispatch(const event::InputEvent& event)
{
    // 记录最新指针位置：长按/双击判定用
    switch (event.type) {
        case event::InputEvent::Type::MouseMove:
        case event::InputEvent::Type::MouseButtonDown:
        case event::InputEvent::Type::MouseButtonUp:
            pointer_pos_ = event.mouse_pos;
            break;
        default:
            break;
    }

    // 输入来源决定焦点环是否可见：键盘操作期间显示 鼠标操作期间隐藏
    if (context_ != nullptr) {
        switch (event.type) {
            case event::InputEvent::Type::KeyDown:
            case event::InputEvent::Type::KeyUp:
            case event::InputEvent::Type::ImePreedit:
            case event::InputEvent::Type::ImeCommit:
                context_->input_mode = InputMode::Keyboard;
                break;
            case event::InputEvent::Type::MouseMove:
            case event::InputEvent::Type::MouseButtonDown:
            case event::InputEvent::Type::MouseButtonUp:
                context_->input_mode = InputMode::Mouse;
                break;
            default:
                break;
        }
    }

    switch (event.type) {
        case event::InputEvent::Type::MouseMove: dispatch_mouse_move(event); break;
        case event::InputEvent::Type::MouseButtonDown:
        case event::InputEvent::Type::MouseButtonUp: dispatch_mouse_button(event); break;
        case event::InputEvent::Type::MouseScroll: dispatch_mouse_scroll(event); break;
        case event::InputEvent::Type::KeyDown:
        case event::InputEvent::Type::KeyUp: dispatch_key(event); break;
        case event::InputEvent::Type::CharInput: dispatch_char(event); break;
        case event::InputEvent::Type::ImePreedit:
        case event::InputEvent::Type::ImeCommit: dispatch_ime(event); break;
    }
}

void EventRouter::dispatch_mouse_move(const event::InputEvent& event)
{
    // 拖动时：优先发给捕获目标
    if (press_.pressed()) {
        raise(press_.pressed(), Event::pointer(Event::Kind::MouseMove, event.mouse_pos));
        return;
    }

    const auto path = hit_path(event.mouse_pos);
    Node* target = path.empty() ? nullptr : path.back();

    if (target != hovered_.node) {
        if (hovered_.valid()) {
            hovered_->set_hovered(false);
            raise(hovered_, Event::pointer(Event::Kind::MouseLeave, event.mouse_pos));
        }
        hovered_ = target;
        if (hovered_.valid()) {
            hovered_->set_hovered(true);
            raise(hovered_, Event::pointer(Event::Kind::MouseEnter, event.mouse_pos));
        }
    }

    if (hovered_.valid()) {
        raise(hovered_, Event::pointer(Event::Kind::Hover, event.mouse_pos));
        raise(hovered_, Event::pointer(Event::Kind::MouseMove, event.mouse_pos));
    }

    // 悬停时更新 resize 光标（拖动分支会提前 return 保持当前形状）
    update_resize_cursor(event.mouse_pos, path);
}

void EventRouter::dispatch_mouse_button(const event::InputEvent& event)
{
    const bool is_down = event.type == event::InputEvent::Type::MouseButtonDown;
    const int button = event.mouse_button;

    // 让控件能读到 Shift/Ctrl：鼠标回调本身不携带修饰键
    if (context_ != nullptr) context_->modifiers = event.mods;

    // 光标自报者优先：窗口 resize 边这类控件声明「这里的指针交互归我」
    const auto path = hit_path(event.mouse_pos);
    Node* target = path.empty() ? nullptr : path.back();
    if (is_down) {
        if (Node* owner = pointer_owner_at(event.mouse_pos)) target = owner;
    }

    if (is_down) {
        if (button == kButtonRight) right_press_pos_ = event.mouse_pos;
        press_.begin(gesture::Target{target}, event.mouse_pos, button, elapsed_);
        if (press_.pressed()) {
            // 只有左键抢焦点 右键不改变焦点 否则右键菜单与焦点关系无法推理
            // 点中不可聚焦子项时交给最近的 focusable 祖先 例如 Radio -> RadioGroup
            if (button == kButtonLeft) {
                Node* focus_target = press_.pressed();
                while (focus_target != nullptr && !focus_target->focusable()) {
                    focus_target = focus_target->parent();
                }
                if (focus_target != nullptr) set_focus(focus_target);
            }
            raise(press_.pressed(), Event::button_event(Event::Kind::MouseDown, event.mouse_pos, button));
        }
        return;
    }

    const bool long_fired = press_.long_press().fired();
    Node* pressed = press_.end();

    if (!pressed) {
        if (target) {
            raise(target, Event::button_event(Event::Kind::MouseUp, event.mouse_pos, button));
        }
        return;
    }

    raise(pressed, Event::button_event(Event::Kind::MouseUp, event.mouse_pos, button));

    if (pressed != target) return;

    // 右键：只发 on_right_click 不触发 on_click 也不参与双击
    // 拖动超过阈值视为拖拽（框选/平移）不发右键 否则每个拖拽结束都会弹菜单
    if (button == kButtonRight) {
        if (right_press_moved(event.mouse_pos)) return;
        raise(pressed, Event::pointer(Event::Kind::RightClick, event.mouse_pos));
        return;
    }

    raise(pressed, Event::button_event(Event::Kind::Click, event.mouse_pos, button));

    // 双击判定：同目标 + 同按钮 + 时间/位置都在阈值内
    if (press_.double_click().register_click(gesture::Target{pressed}, event.mouse_pos, button,
                                             elapsed_, thresholds_)) {
        // 长按已经触发时不再追加双击 避免两套手势同时生效
        if (!long_fired) {
            raise(pressed, Event::button_event(Event::Kind::DoubleClick, event.mouse_pos, button));
        }
    }
}

void EventRouter::update_long_press()
{
    if (!press_.long_press().update(elapsed_, pointer_pos_, thresholds_)) return;

    const glm::vec2 press_pos = press_.long_press().pos();
    const int press_button = press_.long_press().button();
    raise(press_.pressed(), Event::button_event(Event::Kind::LongPress, press_pos, press_button));
}

void EventRouter::dispatch_mouse_scroll(const event::InputEvent& event)
{
    // 滚轮目标必须与光标位置一致：hovered_ 只在 MouseMove 时更新
    // 指针刚移入/滚动前没移动过时 hovered_ 可能还是上一个控件 用它会把滚轮送给错的人
    // 因此先按当前坐标重算命中链 hovered_ 只作为「命中失败」的兜底
    Node* target = nullptr;
    const auto path = hit_path(event.mouse_pos);
    if (!path.empty()) target = path.back();
    if (target == nullptr && hovered_.valid()) target = hovered_.node;
    if (target == nullptr) return;

    glm::vec2 delta{event.scroll_delta_x, event.scroll_delta};
    if (event::has_modifier(event.mods, event::Modifier::Shift) && delta.x == 0.0f) {
        delta.x = delta.y;
        delta.y = 0.0f;
    }
    // 滚轮也算「指针活动」：更新缓存位置 供长按/双击判定使用
    pointer_pos_ = event.mouse_pos;
    raise(target, Event::wheel(event.mouse_pos, delta));
}

Node* EventRouter::key_target() const
{
    // 捕获者优先：右键菜单不抢焦点 靠它接 Esc / 方向键
    // 两者都必须在最上层模态子树内（有模态时） 否则键盘会漏到浮层
    Node* scope = root_ != nullptr ? root_->modal_top() : nullptr;
    auto in_scope = [scope](const Node* node) { return scope == nullptr || contains(scope, node); };
    if (key_capture_.valid() && contains(root_, key_capture_.node) && in_scope(key_capture_.node)) {
        return key_capture_.node;
    }
    if (focus_.get() == nullptr || !in_scope(focus_.get())) return nullptr;
    return focus_.get();
}

bool EventRouter::right_press_moved(glm::vec2 pos) const
{
    if (thresholds_.double_click_slop <= 0.0f) return false;
    return glm::length(pos - right_press_pos_) > thresholds_.double_click_slop;
}

void EventRouter::dispatch_key(const event::InputEvent& event)
{
    if (event.type == event::InputEvent::Type::KeyDown && event.key == event::KeyCode::Tab) {
        focus_next(event::has_modifier(event.mods, event::Modifier::Shift));
        return;
    }

    raise(key_target(),
          Event::key_event(event.type == event::InputEvent::Type::KeyDown ? Event::Kind::KeyDown
                                                                        : Event::Kind::KeyUp,
                           event.key, event.mods));
}

void EventRouter::dispatch_char(const event::InputEvent& event)
{
    raise(key_target(), Event::character(event.codepoint));
}

Node* EventRouter::ime_target() const
{
    // IME 只送给焦点控件（不抢 key_capture 浮层）；必须仍在最上层模态作用域内
    Node* focus = focus_.get();
    if (focus == nullptr || root_ == nullptr || !contains(root_, focus)) return nullptr;
    Node* scope = root_->modal_top();
    if (scope != nullptr && !contains(scope, focus)) return nullptr;
    return focus;
}

void EventRouter::dispatch_ime(const event::InputEvent& event)
{
    if (event.type == event::InputEvent::Type::ImePreedit) {
        raise(ime_target(), Event::ime_preedit(event.text));
    } else {
        raise(ime_target(), Event::ime_commit(event.text));
    }
}

} // namespace xel::ui::input
