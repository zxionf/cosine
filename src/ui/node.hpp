#pragma once

#include "events/key_code.hpp"
#include "graphics/drawable.hpp"
#include "ui/geom/align.hpp"
#include "ui/geom/rect.hpp"
#include "ui/input/cursor.hpp"
#include "ui/input/event.hpp"
#include "ui/input/interaction.hpp"
#include "ui/layout/layout_box.hpp"
#include "ui/layout/layout_params.hpp" // Display / LayoutParams / LayoutSpec
#include "ui/layout/layout_state.hpp"
#include "ui/layout/measure_cache.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/semantics.hpp"
#include "ui/style/box_metrics.hpp"
#include "ui/style/style_types.hpp"
#include "ui/style/style_state.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>
#include <cstddef>
#include <utility>

namespace xel::graphics
{
class FontAtlas;
class DrawList;
} // namespace xel::graphics

namespace xel::ui
{
struct UIContext;
struct Theme;
struct BoxStyle;

// ── 布局阶段与轮次 ────────────────────────────────
// 布局阶段守卫：UIRoot::layout() 期间生效
// 目的：把“布局写入”（arrange 里 set_geometry）与“失效请求”（外部改尺寸）区分开
bool in_layout_pass();

class LayoutPassScope
{
public:
    LayoutPassScope();
    ~LayoutPassScope();
    LayoutPassScope(const LayoutPassScope&) = delete;
    LayoutPassScope& operator=(const LayoutPassScope&) = delete;
};

// 布局轮次：UIRoot::layout() 每轮推进一次；测量缓存以它为跨轮失效键
std::uint64_t layout_epoch();
void advance_layout_epoch();

// ── Node：整棵 UI 树的唯一元素类型（`Node` 是它的别名）─────────────
//
// 能力按层分组 每组只暴露一个入口：
//   几何      —— 只有一份 bounds_（全局坐标） 写只经 set_geometry
//   树        —— children_ 一份存储 挂载只经 adopt
//   可见性    —— visible_ + Display（Hidden 是 display 的一个取值）
//   层叠      —— Layer + z_index → paint_order / layer_paint_order
//   语义      —— 派生投影（semantics() 现读 Interaction 不存副本）
//   交互状态  —— Interaction（input）唯一所有者
//   布局意图  —— LayoutSpec 快照；写入只经 set_layout_spec
//   盒模型    —— BoxMetrics（padding / margin）
//   测量      —— MeasureCache + 脏标记；measure_child 是容器测子项的唯一入口
//   事件      —— 17 个 on_* 钩子
//   调试      —— debug 标记与包围盒绘制
//
// 布局契约有默认实现（`measure = clamp(preferred_size)`、`arrange = set_geometry(slot)`）
// 即“叶子”行为；语义不同的控件自行覆写
class Node : public graphics::Drawable
{
public:
    Node();
    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;
    ~Node() override;

    graphics::TextureHandle texture() const override { return graphics::kFontTexture; }

    // ════════════════════════════════════════════════════════════════
    // 几何：读随处可读 写只经 set_geometry（K3）
    // ════════════════════════════════════════════════════════════════
    // 坐标只有一份存储 且一律是全局坐标：父容器 arrange 子项时传的就是绝对矩形
    // 没有「局部 → 全局」的变换需要维护
    float x()      const { return bounds_.pos.x; }
    float y()      const { return bounds_.pos.y; }
    float width()  const { return bounds_.size.x; }
    float height() const { return bounds_.size.y; }
    Rect bounds()  const { return bounds_; }

    void set_pos(float x, float y) { set_pos(glm::vec2{x, y}); }
    void set_size(float width, float height) { set_size(glm::vec2{width, height}); }
    void set_pos(glm::vec2 pos)
    {
        if (bounds_.pos == pos) return;
        bounds_.pos = pos;
        mark_layout_dirty();
    }
    void set_size(glm::vec2 size)
    {
        if (bounds_.size == size) return;
        bounds_.size = size;
        mark_layout_dirty();
    }

    // 布局写入入口（只能在 arrange 内用）：只改几何 不触发脏标记
    void set_geometry(Rect slot) { bounds_ = slot; }

    // ════════════════════════════════════════════════════════════════
    // 树：存储私有 遍历只有 for_each_child 一条路（K2）
    // ════════════════════════════════════════════════════════════════
    // 只有一条子项列表：“浮在上面”是子项自己的 Layer / z_index 不是第二份存储
    // 因此浮层（弹层/模态/提示）就是所属宿主（通常是 UIRoot）的普通子项：
    // 宿主不裁剪它们 layer_paint_order 负责绘制/命中顺序 递归工具自动覆盖
    virtual void add(std::unique_ptr<Node> child) { adopt(std::move(child)); }
    // 用户内容宿主：多数控件就是自己；ScrollPanel / Section 等复合控件把内容树放在内部容器
    // 非 virtual 的 clear/detach/replace/raise 经它转发 保持 Node* 调用一致
    virtual Node* child_container() { return this; }
    const std::vector<std::unique_ptr<Node>>& children() const { return children_; }

    Node* parent() const { return parent_; }
    void set_parent(Node* parent) { parent_ = parent; }
    // 是否仍挂在某棵树的容器上（延后销毁的 trash 节点为 false）
    bool attached() const { return attached_; }

    std::size_t child_count() const { return children_.size(); }
    Node* child_at(std::size_t index) const
    {
        return index < children_.size() ? children_[index].get() : nullptr;
    }

    void adopt(std::unique_ptr<Node> child);
    void clear_children();
    // 把第 index 个子项的所有权交出去（不销毁）：事件派发期间可先挂到待销毁队列
    std::unique_ptr<Node> detach_child(std::size_t index);
    // 替换第 index 个子项（TabView 换页用）
    void replace_child(std::size_t index, std::unique_ptr<Node> child);
    // 把已有子项移到末尾（插入序置顶 不改 z_index）
    void raise_child(Node* child);

    // 树的唯一遍历入口
    template <class F>
    void for_each_child(F&& f) const
    {
        for (const auto& child : children_) f(*child);
    }

    // 生命周期令牌：容器可能直接销毁子控件 UISystem 用 weak_ptr 判断悬垂
    const std::shared_ptr<const bool>& alive_token() const { return alive_token_; }

    // ════════════════════════════════════════════════════════════════
    // 上下文 / 主题
    // ════════════════════════════════════════════════════════════════
    virtual void set_context(UIContext* context);
    UIContext* context() const
    {
        if (context_) return context_;
        return parent_ ? parent_->context() : nullptr;
    }
    const Theme& ui_theme() const;
    graphics::FontAtlas* font_atlas() const;

    // ════════════════════════════════════════════════════════════════
    // 可见性 / 层叠 / 绘制顺序
    // ════════════════════════════════════════════════════════════════
    // 定义在 layout_params.hpp；别名保持 `Node::Display::Flow` 写法不变
    using Display = ::xel::ui::Display;

    Display display() const { return !visible_ ? Display::Hidden : display_; }
    void set_display(Display value);
    bool visible() const { return visible_; }
    // 值没变就不标脏：每帧重复设置（隐藏状态驱动）不应拖整体重排
    void set_visible(bool visible)
    {
        if (visible_ == visible) return;
        visible_ = visible;
        mark_layout_dirty();
    }

    // 溢出策略：Visible 可超出自身；Clip 裁剪；Scroll 自带滚动
    enum class Overflow
    {
        Visible,
        Clip,
        Scroll,
    };
    virtual Overflow overflow() const { return Overflow::Visible; }
    bool clips_children() const { return overflow() != Overflow::Visible; }

    // 绘制/命中层次：高层的先命中、后绘制
    enum class Layer
    {
        Content,
        Floating,
        Modal,
    };
    virtual Layer layer() const { return Layer::Content; }

    int z_index() const { return z_index_; }
    void set_z_index(int value) { z_index_ = value; }

    // 排序与命中（layer 升序 → z 升序；稳定）
    std::vector<Node*> paint_order() const;
    std::vector<Node*> layer_paint_order() const;
    // 子树结构版本：自身和所有祖先在子项增删/替换/重排时递增
    std::uint64_t structure_version() const { return layout_state_.structure_version(); }

    virtual bool hit_testable() const { return true; }
    // 是否允许命中继续深入子孙：false 时整棵子树穿透
    // 与 hit_testable() 的区别：后者只否定自己 子项仍可单独命中
    virtual bool hit_test_subtree() const { return true; }
    // 边缘热区等优先命中：命中时不再深入子控件
    virtual bool hit_test_priority(glm::vec2 pos) const { (void)pos; return false; }
    virtual bool focusable() const { return false; }
    // 打开模态/对话框时建议的初始焦点：默认无偏好
    virtual Node* preferred_focus() { return nullptr; }

    // ════════════════════════════════════════════════════════════════
    // 语义：派生投影 不存第二份真值
    // ════════════════════════════════════════════════════════════════
    virtual NodeRole semantics_role() const { return NodeRole::Custom; }
    virtual std::string_view semantics_label() const { return {}; }
    virtual bool semantics_expanded() const { return false; }
    // 悬停帮助文字 空表示没有 富内容由宿主提供
    virtual std::string_view semantics_help() const { return {}; }
    // 状态从 Interaction 现读
    Semantics semantics() const;

    // ════════════════════════════════════════════════════════════════
    // 交互状态（由 UISystem 写入）
    // ════════════════════════════════════════════════════════════════
    bool is_enabled() const { return input.enabled; }
    virtual void set_enabled(bool enabled);
    bool is_hovered() const { return input.hovered; }
    void set_hovered(bool hovered) { input.hovered = hovered; }
    bool is_focused() const { return input.focused; }
    void set_focused(bool focused) { input.focused = focused; }
    // 焦点在自身或后代子树内（滚动条聚焦显示等祖先态判断用）
    bool has_focus_within() const { return input.focused || focus_within_; }
    void set_focus_within(bool value) { focus_within_ = value; }
    // 指针在此处时的光标形状：默认不改（Arrow）
    // UISystem 沿命中链由深到浅取第一个非 Arrow 的结果 所以它不需要认识任何具体控件
    virtual CursorShape cursor_at(glm::vec2 pos) const
    {
        (void)pos;
        return CursorShape::Arrow;
    }
    // 焦点可见性由 FocusPolicy 决定（实现与焦点环绘制在 node.cpp）
    bool focus_visible() const;
    void append_focus_ring(graphics::DrawList& list, glm::vec4 rect, float radius) const;
    // 绘制阶段上下文：控件内部用（不需要把 theme/atlas/focus 拆成参数传）
    PaintContext paint_context(graphics::DrawList& list) const;

    // graphics::Drawable：写入 DrawList 的唯一入口
    // 子类不再各自覆写它 而是覆写 paint(PaintContext&) ——
    // 主题 / 字集 / 焦点可见性由这里算好并通过上下文传入
    // 避免每个控件内部再去查（无 context 时会回退到全局静态主题）
    void append_to(graphics::DrawList& list) const final
    {
        PaintContext ctx = paint_context(list);
        paint(ctx);
    }
    virtual void paint(PaintContext& /*ctx*/) const {}

    // ════════════════════════════════════════════════════════════════
    // 布局意图：LayoutSpec 是不可变快照 写入只经 set_layout_spec
    // ════════════════════════════════════════════════════════════════
    // 布局意图：LayoutSpec 是不可变快照 写入只经 set_layout_spec
    // （类型已抽到 ui/layout/layout_params.hpp；这里保留嵌套别名兼容 Node::LayoutSpec）
    using LayoutSpec = ::xel::ui::LayoutSpec;

    LayoutSpec layout_spec() const { return layout_box_.layout_spec(); }
    void set_layout_spec(const LayoutSpec& spec)
    {
        layout_box_.set_layout_spec(spec);
        mark_layout_dirty();
    }

    // 对齐
    void set_align(Align a) { layout_box_.set_align(a); mark_layout_dirty(); }
    std::optional<Align> align_self() const
    {
        return layout_box_.has_align() ? std::optional<Align>(layout_box_.align_self())
                                       : std::nullopt;
    }

    // 尺寸边界与自然尺寸
    void set_min_size(glm::vec2 size) { layout_box_.set_min_size(size); mark_layout_dirty(); }
    void set_max_size(glm::vec2 size) { layout_box_.set_max_size(size); mark_layout_dirty(); }
    glm::vec2 min_size() const { return layout_box_.min_size(); }
    glm::vec2 max_size() const { return layout_box_.max_size(); }
    glm::vec2 clamp_size(glm::vec2 size) const { return layout_box_.clamp_size(size); }
    void set_preferred_size(glm::vec2 size)
    {
        layout_box_.set_preferred_size(size);
        mark_layout_dirty();
    }
    glm::vec2 preferred_size() const { return layout_box_.preferred_size(); }
    // 外部显式指定尺寸：几何与自然尺寸一起改（调试面板「用户改 Size」用）
    void request_size(glm::vec2 size)
    {
        set_preferred_size(size);
        set_size(size);
    }

    // 相对尺寸策略（优先级：fill > percent > preferred）
    void set_fill(bool x, bool y) { layout_box_.set_fill(x, y); mark_layout_dirty(); }
    bool fill_x() const { return layout_box_.fill_x(); }
    bool fill_y() const { return layout_box_.fill_y(); }
    void set_size_percent(glm::vec2 pct) { layout_box_.set_size_percent(pct); mark_layout_dirty(); }
    void set_size_percent(float x, float y) { set_size_percent({x, y}); }
    glm::vec2 size_percent() const { return layout_box_.size_percent(); }
    void set_aspect_ratio(float ratio) { layout_box_.set_aspect_ratio(ratio); mark_layout_dirty(); }
    float aspect_ratio() const { return layout_box_.aspect_ratio(); }
    void set_flex_grow(float grow) { layout_box_.set_flex_grow(grow); mark_layout_dirty(); }
    float flex_grow() const { return layout_box_.flex_grow(); }

    // 绝对定位（Positioned）：按 (x, y) 相对父内容区定位；容器不计入其尺寸
    void set_absolute(bool value);
    bool absolute() const { return display() == Display::Positioned; }
    // 相对偏移与几何位置分离：arrange 会改写 bounds_.pos
    void set_absolute_pos(glm::vec2 pos)
    {
        layout_box_.set_absolute_pos(pos);
        set_display(Display::Positioned);
    }
    glm::vec2 absolute_pos() const { return layout_box_.absolute_pos(); }

    // ════════════════════════════════════════════════════════════════
    // 盒模型：显式调用即「锁住」 主题重刷不覆盖
    // ════════════════════════════════════════════════════════════════
    void set_padding(Edges edges) { layout_box_.set_padding(edges); mark_layout_dirty(); }
    void set_padding(float all) { set_padding(Edges{all, all, all, all}); }
    Edges padding() const { return layout_box_.padding(); }
    bool padding_override() const { return layout_box_.padding_override(); }
    // 主题套用入口（Panel / TabView 的 set_context 用）：显式设定过的内边距不覆盖
    void apply_theme_padding(float all) { layout_box_.apply_theme_padding(all); mark_layout_dirty(); }
    void set_margin(Edges edges) { layout_box_.set_margin(edges); mark_layout_dirty(); }
    void set_margin(float all) { set_margin(Edges{all, all, all, all}); }
    Edges margin() const { return layout_box_.margin(); }

    float padding_left()   const { return layout_box_.padding_left(); }
    float padding_right()  const { return layout_box_.padding_right(); }
    float padding_top()    const { return layout_box_.padding_top(); }
    float padding_bottom() const { return layout_box_.padding_bottom(); }
    float margin_left()    const { return layout_box_.margin_left(); }
    float margin_right()   const { return layout_box_.margin_right(); }
    float margin_top()     const { return layout_box_.margin_top(); }
    float margin_bottom()  const { return layout_box_.margin_bottom(); }

    // ════════════════════════════════════════════════════════════════
    // 测量：契约 + 缓存 + 脏标记
    // ════════════════════════════════════════════════════════════════
    // 默认即叶子行为；语义不同的控件自行覆写（判据：只是
    // 「preferred → clamp / slot → set_geometry」就不必写）
    virtual glm::vec2 measure(glm::vec2 /*constraints*/)
    {
        return clamp_size(preferred_size());
    }
    virtual void arrange(Rect slot) { set_geometry(slot); }

    // 容器测量子项的唯一入口：constraints 是父级内容区可用尺寸
    // （已扣 padding、**未扣 margin**）；结果带 (constraints, 布局轮次) 缓存
    static glm::vec2 measure_child(Node& child, glm::vec2 constraints);

    virtual void mark_layout_dirty() { layout_state_.mark_dirty(); }
    virtual void invalidate_measure() { layout_state_.invalidate_measure(); }
    // 递归失效：主题/密度/字号切换后必须走这个
    void invalidate_measure_recursive() { layout_state_.invalidate_recursive(); }
    void mark_layout_dirty_recursive()
    {
        mark_layout_dirty();
        for_each_child([](Node& child) { child.mark_layout_dirty_recursive(); });
    }
    // 清除脏标记与「已通知祖先」标记（必须递归）
    void clear_layout_dirty() { clear_layout_dirty_recursive(); }
    virtual void clear_layout_dirty_recursive() { layout_state_.clear_dirty_recursive(); }
    // 本轮是否请求过重排
    bool layout_dirty() const { return layout_state_.dirty(); }

    // 测量缓存入口：布局级命中 + 派生输入命中
    bool measure_cache_hit(glm::vec2 constraints) const { return layout_state_.cache_hit(constraints); }
    bool measure_cache_hit(const MeasureKey& probe) const { return layout_state_.cache_hit(probe); }
    glm::vec2 measure_cached() const { return layout_state_.cached(); }
    void store_measure(glm::vec2 constraints, glm::vec2 result) const { layout_state_.store(constraints, result); }
    void store_measure(const MeasureKey& probe, glm::vec2 result) const
    {
        layout_state_.store(probe, result);
    }
    bool measure_valid() const { return layout_state_.valid(); }
    // 本轮已统计过（测过或按规则跳过）：清除“已通知祖先”标记
    void mark_measured() { layout_state_.mark_measured(); }

    // 内容实际占用尺寸（容器在 arrange 里写入）；用于判断是否溢出
    glm::vec2 content_extent() const { return layout_state_.content_extent(); }
    bool content_overflows() const { return layout_state_.content_overflows(bounds_.size); }

    // ════════════════════════════════════════════════════════════════
    // 事件：单一入口 on_event 下面 17 个钩子是它的默认实现
    // ════════════════════════════════════════════════════════════════
    // 派发只调 on_event（带 phase / consumed 的事件对象）；新增事件类型只需
    // 加一个 Kind 与默认分支 不需要动 Node 的接口 需要精细控制的控件可以
    // 直接覆写 on_event 并在不同 phase 做不同事
    virtual bool on_event(input::Event& event);

    virtual bool on_mouse_move(glm::vec2 pos) { (void)pos; return false; }
    virtual void on_hover(glm::vec2 pos) { (void)pos; }
    virtual void on_mouse_leave() {}
    virtual void on_mouse_enter() {}
    virtual bool on_mouse_down(glm::vec2 pos, int button) { (void)pos; (void)button; return false; }
    virtual bool on_mouse_up(glm::vec2 pos, int button) { (void)pos; (void)button; return false; }
    virtual bool on_click(glm::vec2 pos, int button) { (void)pos; (void)button; return false; }
    virtual bool on_right_click(glm::vec2 pos) { (void)pos; return false; }
    virtual bool on_double_click(glm::vec2 pos, int button) { (void)pos; (void)button; return false; }
    virtual bool on_long_press(glm::vec2 pos, int button) { (void)pos; (void)button; return false; }
    virtual bool on_scroll(glm::vec2 pos, glm::vec2 delta) { (void)pos; (void)delta; return false; }
    virtual bool on_key_down(event::KeyCode key, event::Modifier mods) { (void)key; (void)mods; return false; }
    virtual bool on_key_up(event::KeyCode key, event::Modifier mods) { (void)key; (void)mods; return false; }
    virtual bool on_char(char32_t codepoint) { (void)codepoint; return false; }
    virtual void on_focus_gained() { input.focused = true; }
    virtual void on_focus_lost() { input.focused = false; }

    // ════════════════════════════════════════════════════════════════
    // 尺寸策略 / 生命周期 / 样式
    // ════════════════════════════════════════════════════════════════
    // 固定尺寸控件：忽略 constraints 尺寸由 min_size/max_size 决定（Table/FileBrowser）
    virtual bool fixed_size() const { return false; }
    // 铺满父容器：不参与测量协商（模态遮罩这类）
    virtual bool fills_parent() const { return false; }
    // 布局完成后的钩子（Window 用它摆内部 chrome）
    virtual void layout() {}

    // 每帧钩子：推进过渡 再交给控件自己的动画钩子（NVI）
    // 返回 true 表示这一帧仍有活动动画 需要继续重绘
    bool update(float dt)
    {
        style_state_.advance(dt, transition_duration());
        const bool transition_active = style_state_.transition_active();
        return on_update(dt) || transition_active;
    }

    // 状态样式：按角色解析 + 过渡 替代直接 ui_theme().style(...)
    BoxStyle visual_style(StyleRole role, ControlState state) const;
    bool transition_active() const;

    // 单控件圆角覆盖（未设置时用主题的）
    void set_corner_radius(float radius) { radius_override_ = radius; }
    float corner_radius(float fallback) const { return radius_override_.value_or(fallback); }

    // 文字基线相对控件顶边的偏移
    virtual float baseline_offset_for(float h) const { return h * 0.5f; }
    float baseline_offset() const { return baseline_offset_for(height()); }

    // Tab 顺序：>0 显式顺序（小的先）；0 按树序；<0 不参与 Tab
    void set_tab_order(int order) { tab_order_ = order; }
    int tab_order() const { return tab_order_; }

    // ════════════════════════════════════════════════════════════════
    // 调试
    // ════════════════════════════════════════════════════════════════
    void debug() { debug_ = true; }
    void set_debug(bool enabled) { debug_ = enabled; mark_layout_dirty(); }
    bool is_debug() const { return debug_; }
    void debug_recursive();
    void append_debug_tree(graphics::DrawList& list) const;
    void debug_rect(graphics::DrawList& list) const;

protected:
    virtual bool on_update(float /*dt*/) { return false; }
    // 构造期的结构性默认内边距（Vbox/Hbox 的 4px）：不锁定 主题仍可接管
    void set_default_padding(float all) { layout_box_.set_default_padding(all); }
    // 容器 arrange 时记录内容实际占用尺寸
    void set_content_extent(glm::vec2 extent) { layout_state_.set_content_extent(extent); }

    // ── 节点身份 / 树 ───────────
    Rect bounds_;
    std::vector<std::unique_ptr<Node>> children_;
    Node* parent_ = nullptr;
    UIContext* context_ = nullptr;
    bool attached_ = false;
    std::shared_ptr<const bool> alive_token_ = std::make_shared<const bool>(true);
    Display display_ = Display::Flow;
    bool visible_ = true;
    bool focus_within_ = false;
    int z_index_ = 0;
    bool debug_ = false;

    // ── 四个部件 ───────────────
    LayoutBox    layout_box_;  // 布局意图 + 盒模型
    Interaction  input;        // 状态唯一所有者
    StyleState   style_state_; // 样式过渡（内嵌 无堆）
    LayoutState  layout_state_{this}; // 测量缓存 + 脏标记 + 内容占用

    int tab_order_ = 0;

private:
    void bump_structure_version();
    float transition_duration() const;

    std::optional<float> radius_override_;
};
} // namespace xel::ui
