#pragma once

#include "ui/gesture/gesture.hpp"
#include "ui/input/event.hpp"
#include "ui/input/focus_manager.hpp"
#include "ui/system/ui_host.hpp"
#include "events/event.hpp"

#include <glm/glm.hpp>
#include <vector>
#include <functional>
#include <utility>

namespace xel::ui
{
struct UIContext;
struct UiHost;
class Node;
class UIRoot;

namespace input
{
// 指针/键盘事件路由器：把 InputEvent 翻译成控件钩子调用
//
// 从 UISystem 抽出的原因：派发规则（悬停跟踪、按下捕获、冒泡、模态作用域、光标归属）
// 是一整套独立协议 与视口尺寸 / DPI 无关 UISystem 只该做每帧编排
//
// 它持有三份指针状态（hover / press / focus） 因为它们的生命周期与「一次派发」绑定
class EventRouter
{
public:
    struct Hooks
    {
        // 宿主在 resize 边等热区上自报光标；返回 nullptr 表示用默认箭头
        std::function<void(CursorShape)> set_cursor;
    };

    void set_hooks(Hooks hooks)
    {
        hooks_ = std::move(hooks);
        cursor_initialized_ = false;
    }
    void set_root(UIRoot* root) { root_ = root; }
    void set_context(UIContext* context) { context_ = context; }

    void set_thresholds(gesture::Thresholds value) { thresholds_ = value; }
    const gesture::Thresholds& thresholds() const { return thresholds_; }

    void set_elapsed(float seconds) { elapsed_ = seconds; }
    glm::vec2 pointer_pos() const { return pointer_pos_; }

    Node* hovered() const { return hovered_.node; }
    Node* focused() const { return focus_.get(); }
    void set_focus(Node* node);
    void focus_next(bool backwards);

    // 键盘捕获：右键菜单这类不抢焦点但要收键的浮层用
    // 有效且在树内时 KeyDown/KeyUp/Char 先给它 未消费再交给焦点控件
    void set_key_capture(Node* node) { key_capture_ = node; }
    Node* key_capture() const { return key_capture_.node; }

    // 每帧：推进长按；移除已失效的 hover / press / focus 目标
    void update();
    void prune();

    void dispatch(const event::InputEvent& event);

    // resize 热区扫描：沿命中链（最深优先）找第一个自报非 Arrow 光标的控件
    Node* pointer_owner_at(glm::vec2 pos) const;

private:
    void dispatch_mouse_move(const event::InputEvent& event);
    void dispatch_mouse_button(const event::InputEvent& event);
    void dispatch_mouse_scroll(const event::InputEvent& event);
    void dispatch_key(const event::InputEvent& event);
    void dispatch_char(const event::InputEvent& event);
    void dispatch_ime(const event::InputEvent& event);
    Node* ime_target() const;
    void update_resize_cursor(glm::vec2 pos, const std::vector<Node*>& path);
    void update_long_press();
    std::vector<Node*> hit_path(glm::vec2 pos) const;
    // 派发一个语义事件（带 phase）：target → 冒泡到根 遇到 consumed 停
    bool raise(Node* target, Event event) const;
    // 键盘接收者：捕获者（在树内且在模态作用域内）优先 否则焦点控件
    Node* key_target() const;
    // 右键拖拽：按下到抬起的位移上限 超过则不发 RightClick
    bool right_press_moved(glm::vec2 pos) const;

    static constexpr int kButtonLeft = 0;
    static constexpr int kButtonRight = 1;

    UIRoot* root_ = nullptr;
    UIContext* context_ = nullptr;
    Hooks hooks_;

    gesture::Target hovered_;
    gesture::PressSession press_;
    FocusManager focus_;
    gesture::Target key_capture_;
    // 右键按下位置：抬起时用它判断是否属于拖拽（超出阈值就不弹菜单）
    glm::vec2 right_press_pos_{0.0f, 0.0f};

    gesture::Thresholds thresholds_{};
    float elapsed_ = 0.0f;
    glm::vec2 pointer_pos_{0.0f, 0.0f};
    CursorShape last_cursor_ = CursorShape::Arrow;
    bool cursor_initialized_ = false;
};
} // namespace input
} // namespace xel::ui
