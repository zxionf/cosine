#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/geom/rect.hpp"
#include "ui/node.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/popup_placement.hpp"
#include "ui/paint/painters.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/primitives/label.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <cstdint>

namespace xel::ui
{
// 悬停提示卡片：Floating 层 不参与命中 几何由宿主独占
//
// 只覆写 measure 报自然尺寸 不改 arrange：父容器（UIRoot）每帧重排时
// 用 child.x()/measure 重算结果与宿主写入的一致 不会把卡片拉回左上
class HoverHelpCard : public Panel
{
public:
    HoverHelpCard() : Panel(0.0f, 0.0f, 0.0f, 0.0f)
    {
        set_visible(false);
        // 卡片自带内边距：内容是 Vbox/Label 时靠它把文字与边框拉开
        set_padding(ui_theme().padding);
        set_spacing(ui_theme().control_gap);
        set_cross_align(Align::h_stretch());
    }

    Layer layer() const override { return Layer::Floating; }
    // 可交互时才能被命中：纯文字提示不该拦住下层点击
    bool hit_testable() const override { return interactive_; }
    // Blocked 时整棵子树穿透：卡片里的按钮也不该偷偷可点
    bool hit_test_subtree() const override { return interactive_; }
    void set_interactive(bool value) { interactive_ = value; }
    bool interactive() const { return interactive_; }
    // 尺寸由内容决定 父容器不许拉伸
    bool fixed_size() const override { return true; }

    // 点是否落在卡片（含其子孙）内
    bool holds(const Node* node) const
    {
        for (const Node* current = node; current != nullptr; current = current->parent()) {
            if (current == this) return true;
        }
        return false;
    }

    // 目标内容变化/主题变化时丢掉自然尺寸缓存
    void invalidate_natural() { natural_dirty_ = true; }

    // 用给定约束重新测量一次内容 结果记为自然尺寸
    // 自然尺寸必须受约束：否则 arrange 会拿回一个超宽值 把 place 算好的宽度覆盖掉
    glm::vec2 refresh_natural(glm::vec2 constraints)
    {
        const std::uint64_t revision =
            context() != nullptr ? context()->theme_revision() : 0;
        if (!natural_dirty_ && natural_constraints_ == constraints &&
            natural_theme_revision_ == revision) {
            return natural_;
        }
        invalidate_measure_recursive();
        glm::vec2 measured = clamp_size(Vbox::measure(constraints));
        if (is_bounded(constraints.x)) measured.x = std::min(measured.x, constraints.x);
        if (is_bounded(constraints.y)) measured.y = std::min(measured.y, constraints.y);
        natural_ = measured;
        natural_constraints_ = constraints;
        natural_theme_revision_ = revision;
        natural_dirty_ = false;
        return natural_;
    }

    void set_natural_size(glm::vec2 size) { natural_ = size; }
    glm::vec2 natural_size() const { return natural_; }

    glm::vec2 measure(glm::vec2) override { return natural_; }

    // 浮层外观：用 Tooltip 角色而不是面板底色 才能和下层卡片区分开
    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const glm::vec4 rect{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        const BoxStyle style = ui_theme().style(StyleRole::Tooltip, ControlState::Normal);
        const float radius = corner_radius(style.radius);

        ::xel::ui::paint::shadow(list, Rect{bounds_.pos, bounds_.size}, radius, ui_theme());
        graphics::draw_rounded_rect(list, rect, radius, style.fill);
        if (style.border_width > 0.0f) {
            graphics::draw_frame(list, rect, radius, style.border_width, style.border);
        }

        list.push_clip(rect);
        Vbox::paint(ctx);
        list.pop_clip();
    }

private:
    glm::vec2 natural_{0.0f, 0.0f};
    glm::vec2 natural_constraints_{0.0f, 0.0f};
    std::uint64_t natural_theme_revision_ = 0;
    bool natural_dirty_ = true;
    bool interactive_ = false;
};

// 悬停帮助宿主的四个正交参数：
//
//   Reveal    Immediate 立即出现 / Delayed 延迟出现
//   Placement Follow 贴光标 / Anchor 贴控件
//   Tracking  Live 每帧跟手 / Frozen 显形后冻结
//   Entry     Blocked 指针穿透 / Allowed 指针可进入卡片
//
// 四者互不劫持：可交互不等于必须冻结 跟手也不等于指针进不去
// Live 就是每帧重排 跟得紧不紧交给 Anchor 与 Frozen 两个维度去选
//
// 卡片懒创建 目标变化时只换内容 不重复增删浮层
// Node 不存任何提示数据 体积与所有权都不受影响
class HoverHelpHost
{
public:
    // 富内容工厂 返回 nullptr 表示回退到纯文字
    using Factory = std::function<std::unique_ptr<Node>(Node& hovered)>;

    enum class Reveal
    {
        Immediate,
        Delayed,
    };

    enum class Placement
    {
        Follow,
        Anchor,
    };

    enum class Tracking
    {
        Live,
        Frozen,
    };

    enum class Entry
    {
        Blocked,
        Allowed,
    };

    void set_factory(Factory factory)
    {
        factory_ = std::move(factory);
        stale_ = true;
    }

    // 出现时机：Immediate 立即出现 Delayed 按 delay() 等待
    void set_reveal(Reveal mode) { reveal_ = mode; }
    Reveal reveal() const { return reveal_; }
    // Delayed 模式的等待时长
    void set_delay(float seconds) { delay_ = std::max(0.0f, seconds); }
    float delay() const { return delay_; }

    void set_max_width(float width)
    {
        max_width_ = std::max(80.0f, width);
        if (card_ != nullptr) card_->invalidate_natural();
    }

    // 改定位方式要重新摆放 否则卡片停在旧位置看起来像没生效
    void set_placement(Placement mode)
    {
        placement_ = mode;
        placed_ = false;
    }
    Placement placement() const { return placement_; }

    // Live 每帧跟手 Frozen 显形后定一次位
    void set_tracking(Tracking mode)
    {
        tracking_ = mode;
        placed_ = false;
    }
    Tracking tracking() const { return tracking_; }

    // Allowed 时卡片可命中 指针能移到卡片上操作
    void set_entry(Entry mode)
    {
        entry_ = mode;
        if (card_ != nullptr) card_->set_interactive(mode == Entry::Allowed);
    }
    Entry entry() const { return entry_; }

    // 指针离开控件与卡片后多久收起 0 表示立即收起
    void set_leave_delay(float seconds) { leave_delay_ = std::max(0.0f, seconds); }
    float leave_delay() const { return leave_delay_; }

    void set_follow_offset(glm::vec2 offset) { offset_ = offset; }
    glm::vec2 follow_offset() const { return offset_; }

    // 每帧驱动：hovered 是当前悬停控件 cursor 是逻辑坐标下的指针位置
    void update(UIRoot& root, Node* hovered, glm::vec2 cursor, float dt)
    {
        Node* source = help_source(hovered);
        // 指针已移到卡片自己身上：保持当前目标不重置计时
        const bool on_card = card_ != nullptr && card_->visible() && card_->holds(hovered);
        // 指针在控件与卡片之间的空档里：仍视为“正在前往” 否则可交互卡片
        // 永远追不上（从控件走到卡片必然经过两者之外的一段）
        const bool in_transit = !on_card && target_ != nullptr && card_ != nullptr
            && card_->visible() && in_bridge(cursor);
        const bool left = source == nullptr && !on_card && !in_transit;

        // 指针离开了控件和卡片：先走缓冲期 0 则立即收起
        if (left && target_ != nullptr) {
            leave_elapsed_ += std::max(0.0f, dt);
            if (leave_elapsed_ < leave_delay_) {
                // 缓冲期内不重定位 卡片留在原位让指针能追回来
                return;
            }
            target_ = nullptr;
            hide();
            return;
        }
        leave_elapsed_ = 0.0f;

        // 目标变了且指针不在卡片/空档上：切换目标
        if (source != target_ && !on_card && !in_transit) {
            target_ = source;
            stale_ = true;
            elapsed_ = 0.0f;
            // 目标切换时重置翻转 让新目标重新按默认方向放
            flip_x_ = false;
            flip_y_ = false;
            placed_ = false;
        }

        if (target_ == nullptr) {
            hide();
            return;
        }

        // Immediate 不等待
        if (reveal_ == Reveal::Delayed) {
            elapsed_ += std::max(0.0f, dt);
            if (elapsed_ < delay_) {
                hide();
                return;
            }
        }

        if (card_ == nullptr) create_card(root);
        if (stale_) {
            rebuild_content();
            stale_ = false;
        }
        if (card_ == nullptr) return;

        // Live：跟手 Frozen：只定一次；指针未变不重复排
        // 指针前往卡片途中不重定位 否则卡片会被光标推着走 永远追不到
        if (!on_card && !in_transit && should_reposition(cursor)) {
            card_->arrange(place(root, cursor));
            target_rect_ = target_->bounds();
            last_cursor_ = cursor;
        }
        placed_ = true;
        card_->set_visible(true);
    }

    Node* content() const { return card_; }
    Node* target() const { return target_; }
    bool visible() const { return card_ != nullptr && card_->visible(); }

private:
    static Node* help_source(Node* node)
    {
        for (Node* current = node; current != nullptr; current = current->parent()) {
            if (!current->semantics_help().empty()) return current;
        }
        return nullptr;
    }

    // Live 每帧重排 Frozen 只排一次
    // Anchor 位置由控件决定 控件没动就不必重排
    bool should_reposition(glm::vec2 cursor) const
    {
        if (!placed_) return true;
        if (tracking_ == Tracking::Frozen) return false;
        if (placement_ == Placement::Anchor) return rect_changed(target_rect_, target_->bounds());
        return cursor != last_cursor_;
    }

    static bool rect_changed(Rect a, Rect b)
    {
        return a.pos != b.pos || a.size != b.size;
    }

    // 指针是否落在「控件 → 卡片」的过渡区内：两者外扩一圈的并集
    // 只在可交互时有意义 纯文字提示依然立即收起
    bool in_bridge(glm::vec2 cursor) const
    {
        if (entry_ != Entry::Allowed) return false;
        if (target_ == nullptr || card_ == nullptr) return false;
        // 空矩形不参与：未布局的控件会把任意点都算作“在里面”
        if (card_->bounds().size.x <= 0.0f || card_->bounds().size.y <= 0.0f) return false;
        if (target_->bounds().size.x <= 0.0f || target_->bounds().size.y <= 0.0f) return false;
        return expand(target_->bounds(), kBridge).contains(cursor)
            || expand(card_->bounds(), kBridge).contains(cursor);
    }

    static Rect expand(Rect rect, float amount)
    {
        return {{rect.pos.x - amount, rect.pos.y - amount},
                {rect.size.x + amount * 2.0f, rect.size.y + amount * 2.0f}};
    }

    void hide()
    {
        if (card_ != nullptr) card_->set_visible(false);
    }

    void create_card(UIRoot& root)
    {
        auto card = std::make_unique<HoverHelpCard>();
        card->set_interactive(entry_ == Entry::Allowed);
        card_ = card.get();
        root.add(std::move(card));
    }

    void rebuild_content()
    {
        card_->clear_children();
        card_->invalidate_natural();
        card_->set_natural_size({0.0f, 0.0f});
        if (factory_) {
            if (auto custom = factory_(*target_)) {
                card_->add(std::move(custom));
                return;
            }
        }
        auto text = std::make_unique<Label>(std::string{target_->semantics_help()});
        text->set_wrap(true);
        text->set_max_size({max_width_, kUnbounded});
        card_->add(std::move(text));
    }

    // 先确保自然尺寸是最新的 再算位置
    Rect place(UIRoot& root, glm::vec2 cursor)
    {
        const Rect viewport = root.bounds();
        const glm::vec2 natural = card_->refresh_natural({max_width_, kUnbounded});

        if (placement_ == Placement::Follow) {
            return detail::place_popup_at(cursor, natural, viewport, offset_, kMargin,
                                          flip_x_, flip_y_);
        }
        // 锚定模式下指针可进入时不留间隙 指针才能平滑移进去
        const float gap = entry_ == Entry::Allowed ? 0.0f : kAnchorGap;
        return detail::place_popup(target_->bounds(), natural, viewport.size, gap, kMargin);
    }

    static constexpr float kMargin = 8.0f;
    static constexpr float kAnchorGap = 4.0f;
    // 控件与卡片之间的过渡容忍区：可交互卡片靠它把指针接过去
    static constexpr float kBridge = 12.0f;

    Factory factory_;
    Reveal reveal_ = Reveal::Delayed;
    Placement placement_ = Placement::Follow;
    Tracking tracking_ = Tracking::Live;
    Entry entry_ = Entry::Blocked;
    float delay_ = 0.35f;
    float leave_delay_ = 0.0f;
    float max_width_ = 360.0f;
    glm::vec2 offset_{16.0f, 18.0f};
    HoverHelpCard* card_ = nullptr;
    Node* target_ = nullptr;
    float elapsed_ = 0.0f;
    float leave_elapsed_ = 0.0f;
    bool stale_ = false;
    // 本目标是否已经定过位
    bool placed_ = false;
    // 锚定模式下比较控件是否移动过
    Rect target_rect_{};
    glm::vec2 last_cursor_{0.0f, 0.0f};
    bool flip_x_ = false;
    bool flip_y_ = false;
};
} // namespace xel::ui
