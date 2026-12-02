#pragma once

#include "ui/element/node.hpp"

#include <glm/glm.hpp>

#include <memory>

namespace xel::ui::gesture
{
// 交互目标：同时记录指针与生命周期令牌。
// 控件可能被容器直接销毁（clear_children / set_content），此时令牌过期，
// 指针即使非空也不能解引用。
struct Target
{
    Node* node = nullptr;
    std::weak_ptr<const bool> token;

    Target() = default;
    // 从 Node* 构造时必须同时抓生命周期令牌，否则 valid() 恒为 false。
    Target(Node* n) { set(n); } // NOLINT(google-explicit-constructor): 允许 Target{n}

    void set(Node* n)
    {
        node = n;
        token = n ? n->alive_token() : std::weak_ptr<const bool>{};
    }
    void clear() { node = nullptr; token.reset(); }
    bool valid() const { return node != nullptr && !token.expired(); }

    Target& operator=(Node* n) { set(n); return *this; }
    Target& operator=(std::nullptr_t) { clear(); return *this; }

    operator Node*() const { return node; }
    Node* operator->() const { return node; }
    explicit operator bool() const { return valid(); }
};

// 手势阈值：0 表示关闭对应手势。
struct Thresholds
{
    float double_click_ms = 400.0f;
    float long_press_ms = 600.0f;
    float double_click_slop = 6.0f;
};

// 双击判定：同目标 + 同按钮 + 时间/位置都在阈值内。
class DoubleClick
{
public:
    // 按下并抬起都落在同一目标上时调用。返回 true 表示这是第二次点击。
    bool register_click(Target target, glm::vec2 pos, int button, float now,
                        const Thresholds& thresholds);
    void reset() { last_.valid = false; }

private:
    struct Record
    {
        Target target;
        glm::vec2 pos{0.0f, 0.0f};
        int button = -1;
        float time = 0.0f;
        bool valid = false;
    };
    Record last_;
};

// 长按判定：按下后指针仍在目标内、超过阈值时间 → 触发一次。
class LongPress
{
public:
    void begin(Target target, glm::vec2 pos, int button, float now);
    void cancel();
    // 每帧推进；返回 true 表示本帧刚触发（同一按下次只触发一次）。
    bool update(float now, glm::vec2 pointer_pos, const Thresholds& thresholds);

    bool active() const { return active_; }
    // 本次按下是否已经触发过长按（用于抑制随后的双击）。
    bool fired() const { return fired_; }
    Target target() const { return target_; }
    glm::vec2 pos() const { return pos_; }
    int button() const { return button_; }

private:
    Target target_;
    glm::vec2 pos_{0.0f, 0.0f};
    int button_ = -1;
    float time_ = 0.0f;
    bool active_ = false;
    bool fired_ = false;
};

// 按下 → 抬起的手势会话：把「谁被按下」与两条手势的判定合成一个对象。
class PressSession
{
public:
    void begin(Target target, glm::vec2 pos, int button, float now);
    // 抬起：返回被按下时的目标（调用方决定是否发 click）。
    Target end();
    void clear();

    bool active() const { return pressed_.valid(); }
    Target pressed() const { return pressed_; }

    LongPress& long_press() { return long_press_; }
    const LongPress& long_press() const { return long_press_; }
    DoubleClick& double_click() { return double_click_; }

private:
    Target pressed_;
    LongPress long_press_;
    DoubleClick double_click_;
};
} // namespace xel::ui::gesture
