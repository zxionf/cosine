#include "ui/widgets/composites/debug_window.hpp"
#include "ui/input/hit_test.hpp"

#include "core/utf8.hpp"
#include "graphics/text/text_debug.hpp"
#include "ui/semantics.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/section.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/grid.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <string_view>
#include <utility>

namespace xel::ui
{
namespace
{
bool contains_node(const Node* root, const Node* target)
{
    // target 可能是已销毁指针：只做指针比较 不解引用 target
    if (root == nullptr || target == nullptr) return false;
    if (root == target) return true;
    for (const auto& child : root->children()) {
        if (contains_node(child.get(), target)) return true;
    }
    return false;
}

std::string lower_ascii(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle)
{
    if (needle.empty()) return true;
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

void set_debug_recursive(Node& node, bool enabled, const Node* skip)
{
    if (&node == skip) return;
    node.set_debug(enabled);
    for (const auto& child : node.children()) {
        if (child) set_debug_recursive(*child, enabled, skip);
    }
}

void apply_text_debug_recursive(Node& node, const Node* skip,
                                const graphics::TextDebugOptions& options)
{
    if (&node == skip) return;
    if (auto* label = dynamic_cast<Label*>(&node)) {
        label->set_text_debug(options);
    } else if (auto* button = dynamic_cast<Button*>(&node)) {
        button->set_text_debug(options);
    } else if (auto* window = dynamic_cast<Window*>(&node)) {
        window->set_text_debug(options);
    }
    for (const auto& child : node.children()) {
        if (child) apply_text_debug_recursive(*child, skip, options);
    }
}

struct Counts
{
    std::size_t nodes = 0;
    std::size_t hidden = 0;
    std::size_t leaves = 0;
    std::size_t depth = 0;
};

void count_nodes(const Node& node, const Node* skip, int depth, Counts& out)
{
    if (&node == skip) return;
    ++out.nodes;
    if (!node.visible()) ++out.hidden;
    if (node.children().empty()) ++out.leaves;
    out.depth = std::max(out.depth, static_cast<std::size_t>(depth));
    for (const auto& child : node.children()) {
        if (child) count_nodes(*child, skip, depth + 1, out);
    }
}

std::size_t count_subtree(const Node& node, const Node* skip)
{
    if (&node == skip) return 0;
    std::size_t total = 1;
    for (const auto& child : node.children()) {
        if (child) total += count_subtree(*child, skip);
    }
    return total;
}

std::unique_ptr<DragFloat> make_drag(float min_value, float max_value, float value,
                                     int precision = 0)
{
    auto drag = std::make_unique<DragFloat>("", 150.0f);
    drag->set_range(min_value, max_value);
    drag->set_precision(precision);
    drag->set_value(value);
    drag->set_step(1.0f);
    return drag;
}

Grid* add_grid(Node& owner)
{
    auto grid = std::make_unique<Grid>(0.0f, 0.0f, 0.0f, 0.0f);
    grid->set_column_widths({88.0f, -1.0f});
    grid->set_padding(0.0f);
    grid->set_spacing(6.0f, 4.0f);
    grid->set_cell_align(Align::center_left());
    Grid* raw = grid.get();
    owner.add(std::move(grid));
    return raw;
}

void add_row(Grid& grid, std::string label, std::unique_ptr<Node> field)
{
    grid.add(std::make_unique<Label>(std::move(label)));
    grid.add(std::move(field));
}

Label* add_info(Node& owner, std::string text)
{
    auto label = std::make_unique<Label>(std::move(text));
    label->set_wrap(true);
    Label* raw = label.get();
    owner.add(std::move(label));
    return raw;
}

Section* add_section(Node& owner, std::string title, bool expanded = true)
{
    auto section = std::make_unique<Section>(std::move(title));
    section->set_expanded(expanded);
    Section* raw = section.get();
    owner.add(std::move(section));
    return raw;
}

std::string dim_text(float value)
{
    return value >= 1.0e6f ? "inf" : std::format("{:.0f}", value);
}

std::string bool_text(bool value)
{
    return value ? "yes" : "no";
}

std::string density_text(Density density)
{
    switch (density) {
        case Density::Compact: return "compact";
        case Density::Normal: return "normal";
        case Density::Spacious: return "spacious";
    }
    return "normal";
}
} // namespace

DebugWindow::DebugWindow(UIRoot& root) : DebugWindow(root, Options{}) {}

DebugWindow::DebugWindow(UIRoot& root, Options options) : root_(&root)
{
    follow_ = options.follow_hover;
    hover_delay_ = std::max(0.0f, options.hover_delay);
    root_alive_ = root.alive_token();

    auto window = std::make_unique<Window>(options.title, options.position, options.size);
    window->set_min_size({620.0f, 360.0f});
    window->set_size({std::max(options.size.x, 620.0f), std::max(options.size.y, 360.0f)});
    window->set_always_on_top(true);
    window->set_resizable(true);
    // Close hides the window without destroying the widget so it can be reopened.
    window->set_on_close([this] {
        hide();
        return false;
    });
    window_ = window.get();
    root_->add(std::move(window));
    window_->set_visible(options.visible);

    build();
    refresh();
}

DebugWindow::~DebugWindow()
{
    if (window_ == nullptr) return;
    if (root_alive_.expired()) return;
    root_->remove(window_);
    window_ = nullptr;
}

void DebugWindow::show()
{
    if (window_ == nullptr) return;
    window_->set_visible(true);
    window_->raise();
    refresh();
}

void DebugWindow::hide()
{
    if (window_ != nullptr) window_->set_visible(false);
}

void DebugWindow::toggle()
{
    if (visible()) hide();
    else show();
}

bool DebugWindow::visible() const
{
    return window_ != nullptr && window_->visible();
}

void DebugWindow::set_target(Node* node)
{
    set_target_internal(node, true, node != nullptr);
}

void DebugWindow::set_follow_hover(bool follow)
{
    follow_ = follow;
    hover_candidate_ = nullptr;
    hover_time_ = 0.0f;
    if (follow_box_ != nullptr) follow_box_->set_checked(follow_);
}

void DebugWindow::set_filter(std::string text)
{
    if (filter_text_ == text) return;
    if (filter_text_.empty() && !text.empty()) capture_expanded();
    filter_text_ = std::move(text);
    rebuild_tree(false);
    update_target_info();
}
void DebugWindow::set_active_tab(int index)
{
    if (tabs_ != nullptr) tabs_->set_selected(index);
}

int DebugWindow::active_tab() const
{
    return tabs_ != nullptr ? tabs_->selected() : -1;
}

void DebugWindow::set_frame_stats(const graphics::FrameStats& stats)
{
    frame_stats_ = stats;
    has_frame_stats_ = true;
}

void DebugWindow::refresh()
{
    if (window_ == nullptr) return;
    rebuild_tree(true);
    update_target_info();
    update_properties();
    update_layout_page();
    update_stats();
    tree_hash_cache_ = tree_signature();
}

void DebugWindow::build()
{
    Vbox* content = window_->content();
    content->set_padding(6.0f);
    content->set_spacing(6.0f);
    content->set_cross_align(Align::h_stretch());

    auto toolbar = std::make_unique<Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    toolbar->set_padding(0.0f);
    toolbar->set_spacing(6.0f);
    toolbar->set_cross_align(Align::center_left());
    toolbar->set_fill(true, false);
    toolbar->set_min_size({0.0f, root_->ui_theme().control_height});

    auto follow = std::make_unique<Checkbox>("Pick hover", follow_, [this](bool checked) {
        set_follow_hover(checked);
    });
    follow_box_ = follow.get();
    toolbar->add(std::move(follow));
    toolbar->add(std::make_unique<Label>("Filter"));

    auto filter = std::make_unique<TextInput>("", 180.0f);
    filter->set_flex_grow(1.0f);
    filter->set_on_change([this](const std::string& value) { set_filter(value); });
    filter_ = filter.get();
    toolbar->add(std::move(filter));

    toolbar->add(std::make_unique<Button>("Clear", [this] { set_target(nullptr); }));
    toolbar->add(std::make_unique<Button>("Refresh", [this] { refresh(); }));
    toolbar->add(std::make_unique<Button>("Expand", [this] {
        if (tree_ == nullptr) return;
        // 先清意图再改树：否则 capture_expanded 会把刚展开的状态又采回来
        collapsed_nodes_.clear();
        tree_->expand_all();
        sync_tree_selection();
    }));
    toolbar->add(std::make_unique<Button>("Collapse", [this] {
        if (tree_ == nullptr) return;
        collapsed_nodes_.clear();
        tree_->collapse_all();
        // collapse_all 只折叠有子项的节点 采集时自动填满 collapsed_nodes_
        capture_expanded();
        sync_tree_selection();
    }));
    content->add(std::move(toolbar));

    auto left = std::make_unique<Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    left->set_padding(0.0f);
    left->set_spacing(4.0f);
    left->set_cross_align(Align::h_stretch());
    left->set_min_size({160.0f, 0.0f});

    auto tree = std::make_unique<TreeView>(220.0f, 300.0f);
    tree->set_min_size({160.0f, 120.0f});
    tree->set_max_size({1.0e5f, 1.0e5f});
    tree->set_preferred_size({220.0f, 300.0f});
    tree->set_flex_grow(1.0f);
    tree->set_on_select([this](const std::vector<int>& path) {
        const auto it = path_nodes_.find(path_key(path));
        if (it == path_nodes_.end() || it->second == nullptr) return;
        set_target_internal(it->second, false, true);
    });
    tree_ = tree.get();
    left->add(std::move(tree));

    tree_status_ = add_info(*left, "waiting for layout");

    auto right = std::make_unique<TabView>();
    right->set_fill(true, true);
    right->set_min_size({260.0f, 0.0f});
    right->set_padding(0.0f);
    right->set_tab_gap(4.0f);
    tabs_ = right.get();
    build_inspector_page();
    build_layout_page();
    build_text_page();
    build_stats_page();
    tabs_->set_selected(0);

    auto splitter = std::make_unique<Splitter>(0.0f, 0.0f, Splitter::Orientation::Horizontal);
    splitter->set_min_size({0.0f, 160.0f});
    splitter->set_flex_grow(1.0f);
    splitter->set_fixed_first(250.0f);
    splitter_ = splitter.get();
    splitter_->set_panes(std::move(left), std::move(right));
    content->add(std::move(splitter));

    status_ = add_info(*content, "Hover a widget or select a node from the tree");
}

void DebugWindow::build_inspector_page()
{
    auto page = std::make_unique<ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    page->set_surface_style(Panel::SurfaceStyle::None);
    page->set_padding({4.0f, 4.0f, 0.0f, 4.0f});
    page->set_min_size({0.0f, 0.0f});
    page->set_max_size({1.0e5f, 1.0e5f});
    Vbox* body = page->content();
    body->set_padding(0.0f);
    body->set_spacing(8.0f);
    body->set_cross_align(Align::h_stretch());

    Section* identity = add_section(*body, "Identity");
    Grid* identity_grid = add_grid(*identity);
    auto role = std::make_unique<Label>("-");
    auto label = std::make_unique<Label>("-");
    auto parent = std::make_unique<Label>("-");
    auto children = std::make_unique<Label>("-");
    auto address = std::make_unique<Label>("-");
    identity_role_ = role.get();
    identity_label_ = label.get();
    identity_parent_ = parent.get();
    identity_children_ = children.get();
    identity_ptr_ = address.get();
    identity_label_->set_wrap(true);
    identity_parent_->set_wrap(true);
    add_row(*identity_grid, "Role", std::move(role));
    add_row(*identity_grid, "Label", std::move(label));
    add_row(*identity_grid, "Parent", std::move(parent));
    add_row(*identity_grid, "Children", std::move(children));
    add_row(*identity_grid, "Address", std::move(address));

    Section* transform = add_section(*body, "Transform", true);
    Grid* transform_grid = add_grid(*transform);
    auto pos_x = make_drag(-1.0e5f, 1.0e5f, 0.0f, 1);
    auto pos_y = make_drag(-1.0e5f, 1.0e5f, 0.0f, 1);
    auto size_w = make_drag(0.0f, 1.0e5f, 0.0f, 1);
    auto size_h = make_drag(0.0f, 1.0e5f, 0.0f, 1);
    auto z = make_drag(-1000.0f, 1000.0f, 0.0f, 0);
    auto flex = make_drag(0.0f, 100.0f, 0.0f, 2);
    auto tab_order = make_drag(-1.0f, 1000.0f, 0.0f, 0);
    pos_x_ = pos_x.get();
    pos_y_ = pos_y.get();
    size_w_ = size_w.get();
    size_h_ = size_h.get();
    z_ = z.get();
    flex_ = flex.get();
    tab_order_ = tab_order.get();
    pos_x_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto position = target_position();
        position.x = value;
        apply_position(position);
    });
    pos_y_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto position = target_position();
        position.y = value;
        apply_position(position);
    });
    size_w_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->bounds().size;
        size.x = value;
        apply_size(size);
    });
    size_h_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->bounds().size;
        size.y = value;
        apply_size(size);
    });
    z_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        target_->set_z_index(static_cast<int>(std::lround(value)));
        if (root_ != nullptr) root_->mark_layout_dirty();
    });
    flex_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        target_->set_flex_grow(std::max(0.0f, value));
        touch(target_);
    });
    tab_order_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        target_->set_tab_order(static_cast<int>(std::lround(value)));
    });
    add_row(*transform_grid, "X", std::move(pos_x));
    add_row(*transform_grid, "Y", std::move(pos_y));
    add_row(*transform_grid, "Width", std::move(size_w));
    add_row(*transform_grid, "Height", std::move(size_h));
    add_row(*transform_grid, "Z index", std::move(z));
    add_row(*transform_grid, "Flex", std::move(flex));
    add_row(*transform_grid, "Tab order", std::move(tab_order));

    Section* box = add_section(*body, "Box");
    Grid* box_grid = add_grid(*box);
    auto pad = make_drag(-1.0e4f, 1.0e4f, 0.0f, 0);
    auto margin = make_drag(-1.0e4f, 1.0e4f, 0.0f, 0);
    auto min_w = make_drag(0.0f, 1.0e5f, 0.0f, 0);
    auto min_h = make_drag(0.0f, 1.0e5f, 0.0f, 0);
    auto max_w = make_drag(0.0f, 1.0e5f, 0.0f, 0);
    auto max_h = make_drag(0.0f, 1.0e5f, 0.0f, 0);
    pad_ = pad.get();
    margin_ = margin.get();
    min_w_ = min_w.get();
    min_h_ = min_h.get();
    max_w_ = max_w.get();
    max_h_ = max_h.get();
    pad_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        target_->set_padding(value);
        touch(target_);
    });
    margin_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        target_->set_margin(value);
        touch(target_);
    });
    min_w_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->min_size();
        size.x = value;
        target_->set_min_size(size);
        touch(target_);
    });
    min_h_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->min_size();
        size.y = value;
        target_->set_min_size(size);
        touch(target_);
    });
    max_w_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->max_size();
        size.x = value;
        target_->set_max_size(size);
        touch(target_);
    });
    max_h_->set_on_change([this](float value) {
        if (updating_ || target_ == nullptr) return;
        auto size = target_->max_size();
        size.y = value;
        target_->set_max_size(size);
        touch(target_);
    });
    add_row(*box_grid, "Padding", std::move(pad));
    add_row(*box_grid, "Margin", std::move(margin));
    add_row(*box_grid, "Min W", std::move(min_w));
    add_row(*box_grid, "Min H", std::move(min_h));
    add_row(*box_grid, "Max W", std::move(max_w));
    add_row(*box_grid, "Max H", std::move(max_h));
    box_edges_ = add_info(*box, "-");

    Section* state = add_section(*body, "State");
    auto state_box = std::make_unique<Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    state_box->set_padding(0.0f);
    state_box->set_spacing(4.0f);
    state_box->set_cross_align(Align::top_left());
    auto visible = std::make_unique<Checkbox>("Visible", true, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_visible(checked);
        touch(target_);
    });
    auto enabled = std::make_unique<Checkbox>("Enabled", true, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_enabled(checked);
        touch(target_);
    });
    auto absolute = std::make_unique<Checkbox>("Absolute", false, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_absolute(checked);
        touch(target_);
    });
    auto debug = std::make_unique<Checkbox>("Debug box", false, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_debug(checked);
        if (root_ != nullptr) root_->set_debug(true);
    });
    auto debug_subtree = std::make_unique<Checkbox>(
        "Debug subtree", false, [this](bool checked) {
            if (target_ == nullptr) return;
            subtree_debug_ = checked;
            set_debug_recursive(*target_, checked, window_);
            if (root_ != nullptr) root_->set_debug(true);
        });
    auto fill_x = std::make_unique<Checkbox>("Fill width", false, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_fill(checked, target_->fill_y());
        touch(target_);
    });
    auto fill_y = std::make_unique<Checkbox>("Fill height", false, [this](bool checked) {
        if (updating_ || target_ == nullptr) return;
        target_->set_fill(target_->fill_x(), checked);
        touch(target_);
    });
    visible_ = visible.get();
    enabled_ = enabled.get();
    absolute_ = absolute.get();
    debug_ = debug.get();
    debug_subtree_ = debug_subtree.get();
    fill_x_ = fill_x.get();
    fill_y_ = fill_y.get();
    state_box->add(std::move(visible));
    state_box->add(std::move(enabled));
    state_box->add(std::move(absolute));
    state_box->add(std::move(debug));
    state_box->add(std::move(debug_subtree));
    state_box->add(std::move(fill_x));
    state_box->add(std::move(fill_y));
    state->add(std::move(state_box));
    state_info_ = add_info(*state, "-");
    semantics_info_ = add_info(*state, "-");

    Section* actions = add_section(*body, "Actions");
    auto action_row = std::make_unique<Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    action_row->set_padding(0.0f);
    action_row->set_spacing(4.0f);
    action_row->set_cross_align(Align::center_left());
    action_row->add(std::make_unique<Button>("Parent", [this] {
        if (target_ != nullptr && target_->parent() != nullptr) {
            set_target_internal(target_->parent(), true, true);
        }
    }));
    action_row->add(std::make_unique<Button>("First child", [this] {
        if (target_ != nullptr && target_->child_count() > 0) {
            set_target_internal(target_->child_at(0), true, true);
        }
    }));
    action_row->add(std::make_unique<Button>("Hovered", [this] {
        if (uisys_ == nullptr) return;
        set_target_internal(uisys_->hovered(), true, true);
    }));
    action_row->add(std::make_unique<Button>("Focus", [this] {
        if (uisys_ != nullptr && target_ != nullptr) uisys_->set_focus(target_);
    }));
    action_row->add(std::make_unique<Button>("Clear", [this] { set_target(nullptr); }));
    actions->add(std::move(action_row));

    editable_ = {identity_role_, identity_label_, identity_parent_, identity_children_,
                 identity_ptr_, pos_x_, pos_y_, size_w_, size_h_, z_, flex_, tab_order_,
                 pad_, margin_, min_w_, min_h_, max_w_, max_h_, visible_, enabled_, absolute_,
                 debug_, debug_subtree_, fill_x_, fill_y_};

    tabs_->add_page("Inspect", std::move(page));
}

void DebugWindow::build_layout_page()
{
    auto page = std::make_unique<ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    page->set_surface_style(Panel::SurfaceStyle::None);
    page->set_padding(8.0f);
    page->set_min_size({0.0f, 0.0f});
    page->set_max_size({1.0e5f, 1.0e5f});
    Vbox* body = page->content();
    body->set_padding(0.0f);
    body->set_spacing(8.0f);
    body->set_cross_align(Align::h_stretch());

    Section* section = add_section(*body, "Layout state");
    layout_bounds_label_ = add_info(*section, "bounds: -");
    layout_measured_ = add_info(*section, "measured: -");
    layout_content_ = add_info(*section, "content: -");
    layout_state_ = add_info(*section, "state: -");
    layout_spec_ = add_info(*section, "spec: -");
    layout_box_ = add_info(*section, "box: -");
    layout_semantics_ = add_info(*section, "semantics: -");

    Section* notes = add_section(*body, "Notes");
    add_info(*notes, "Position is absolute for positioned nodes. Flow nodes remain owned by their parent layout.");
    add_info(*notes, "Padding and margin edits lock the value against theme reapplication.");

    tabs_->add_page("Layout", std::move(page));
}

void DebugWindow::build_text_page()
{
    auto page = std::make_unique<ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    page->set_surface_style(Panel::SurfaceStyle::None);
    page->set_padding(8.0f);
    page->set_min_size({0.0f, 0.0f});
    page->set_max_size({1.0e5f, 1.0e5f});
    Vbox* body = page->content();
    body->set_padding(0.0f);
    body->set_spacing(8.0f);
    body->set_cross_align(Align::h_stretch());

    Section* section = add_section(*body, "Text debug");
    add_info(*section, "Glyph boxes / line box / baseline / advance. Applies to Label, Button and Window.");

    auto glyph_boxes = std::make_unique<Checkbox>("Glyph boxes", false,
                                                  [this](bool) { apply_text_options(); });
    auto line_box = std::make_unique<Checkbox>("Line box", false,
                                               [this](bool) { apply_text_options(); });
    auto baseline = std::make_unique<Checkbox>("Baseline", false,
                                               [this](bool) { apply_text_options(); });
    auto advance = std::make_unique<Checkbox>("Advance ticks", false,
                                               [this](bool) { apply_text_options(); });
    glyph_boxes_ = glyph_boxes.get();
    line_box_ = line_box.get();
    baseline_ = baseline.get();
    advance_ = advance.get();
    section->add(std::move(glyph_boxes));
    section->add(std::move(line_box));
    section->add(std::move(baseline));
    section->add(std::move(advance));

    auto apply_all = std::make_unique<Checkbox>("Apply to all UI", true,
                                                [this](bool) { apply_text_options(); });
    apply_all_ = apply_all.get();
    section->add(std::move(apply_all));

    Grid* grid = add_grid(*section);
    auto color = std::make_unique<ColorInput>("", 260.0f);
    color->set_palette({
        {0.20f, 1.00f, 0.85f, 0.85f},
        {1.00f, 0.45f, 0.45f, 0.85f},
        {0.45f, 0.85f, 1.00f, 0.85f},
        {0.55f, 1.00f, 0.45f, 0.85f},
        {1.00f, 0.85f, 0.35f, 0.85f},
        {0.95f, 0.95f, 0.95f, 0.85f},
    });
    color->set_value({0.20f, 1.00f, 0.85f, 0.85f});
    color->set_on_change([this](glm::vec4) { apply_text_options(); });
    text_color_ = color.get();
    auto thickness = make_drag(0.5f, 6.0f, 1.0f, 1);
    thickness->set_on_change([this](float) { apply_text_options(); });
    text_thickness_ = thickness.get();
    add_row(*grid, "Color", std::move(color));
    add_row(*grid, "Thickness", std::move(thickness));

    auto buttons = std::make_unique<Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    buttons->set_padding(0.0f);
    buttons->set_spacing(4.0f);
    buttons->add(std::make_unique<Button>("Apply", [this] { apply_text_options(); }));
    buttons->add(std::make_unique<Button>("Reset", [this] {
        glyph_boxes_->set_checked(false);
        line_box_->set_checked(false);
        baseline_->set_checked(false);
        advance_->set_checked(false);
        text_debug_active_ = false;
        apply_text_options();
    }));
    section->add(std::move(buttons));
    text_status_ = add_info(*section, "text debug: off");

    tabs_->add_page("Text", std::move(page));
}

void DebugWindow::build_stats_page()
{
    auto page = std::make_unique<ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    page->set_surface_style(Panel::SurfaceStyle::None);
    page->set_padding(8.0f);
    page->set_min_size({0.0f, 0.0f});
    page->set_max_size({1.0e5f, 1.0e5f});
    Vbox* body = page->content();
    body->set_padding(0.0f);
    body->set_spacing(8.0f);
    body->set_cross_align(Align::h_stretch());

    Section* ui_section = add_section(*body, "UI");
    stats_ui_ = add_info(*ui_section, "-");
    stats_theme_ = add_info(*ui_section, "-");

    Section* tree_section = add_section(*body, "Tree");
    stats_tree_ = add_info(*tree_section, "-");
    stats_target_ = add_info(*tree_section, "-");

    Section* frame_section = add_section(*body, "Frame");
    stats_frame_ = add_info(*frame_section, "frame stats: not provided");
    stats_draw_ = add_info(*frame_section, "draw stats: -");

    tabs_->add_page("Stats", std::move(page));
}

void DebugWindow::set_target_internal(Node* node, bool reveal, bool stop_follow)
{
    if (node != nullptr && (node == window_ || is_own(node) || !contains_node(root_, node))) {
        node = nullptr;
    }
    if (stop_follow) set_follow_hover(false);
    if (target_ == node) {
        if (reveal) reveal_target();
        sync_tree_selection();
        update_target_info();
        update_properties();
        update_layout_page();
        return;
    }

    const bool text_all = apply_all_ != nullptr && apply_all_->checked();
    if (text_debug_active_ && !text_all && target_ != nullptr) {
        graphics::TextDebugOptions off;
        apply_text_debug_recursive(*target_, window_, off);
    }
    target_ = node;
    target_token_ = node != nullptr ? node->alive_token() : std::weak_ptr<const bool>{};
    subtree_debug_ = false;
    if (debug_subtree_ != nullptr) debug_subtree_->set_checked(false);
    if (reveal) reveal_target();
    sync_tree_selection();
    update_target_info();
    update_properties();
    update_layout_page();
    if (text_debug_active_) apply_text_options();
}

glm::vec2 DebugWindow::target_position() const
{
    if (target_ == nullptr) return {0.0f, 0.0f};
    return target_->absolute() ? target_->absolute_pos() : target_->bounds().pos;
}

void DebugWindow::apply_position(glm::vec2 position)
{
    if (target_ == nullptr) return;
    if (target_->absolute()) target_->set_absolute_pos(position);
    target_->set_pos(position);
    touch(target_);
}

void DebugWindow::apply_size(glm::vec2 size)
{
    if (target_ == nullptr) return;
    target_->request_size({std::max(0.0f, size.x), std::max(0.0f, size.y)});
    touch(target_);
}

void DebugWindow::touch(Node* node) const
{
    if (node == nullptr) return;
    node->mark_layout_dirty();
    if (node->parent() != nullptr) node->parent()->mark_layout_dirty();
}

bool DebugWindow::is_own(const Node* node) const
{
    if (node == nullptr || window_ == nullptr) return false;
    for (const Node* current = node; current != nullptr; current = current->parent()) {
        if (current == window_) return true;
    }
    return false;
}

std::string DebugWindow::node_title(const Node& node)
{
    if (dynamic_cast<const UIRoot*>(&node) != nullptr) return "UIRoot";
    const std::string role(to_string(node.semantics_role()));
    std::string label = shorten(node.semantics_label(), 34);
    if (label.empty()) return std::format("[{}]", role);
    return std::format("[{}] {}", role, label);
}

std::string DebugWindow::path_key(const std::vector<int>& path)
{
    std::string key;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i != 0) key.push_back('/');
        key += std::to_string(path[i]);
    }
    return key;
}

std::string DebugWindow::shorten(std::string_view text, std::size_t max_codepoints)
{
    std::size_t index = 0;
    std::size_t count = 0;
    while (index < text.size() && count < max_codepoints) {
        (void)graphics::utf8_decode(text, index);
        ++count;
    }
    if (index >= text.size()) return std::string(text);
    return std::string(text.substr(0, index)) + "...";
}

std::size_t DebugWindow::hash_tree(const Node& node, std::size_t hash) const
{
    if (&node == window_) return hash;
    const auto mix = [&hash](std::size_t value) {
        hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
    };
    // 只混入「结构」：身份 + 子项数 + 角色
    // 绝不能混 semantics_label()：Label/Button 的文本是运行时数据（FPS、坐标、统计）
    // 混进来会让签名每帧变化 → 每帧 rebuild_tree → 滚动位置被反复清零
    mix(reinterpret_cast<std::uintptr_t>(&node));
    mix(node.child_count());
    mix(static_cast<std::size_t>(node.semantics_role()));
    for (const auto& child : node.children()) {
        if (child) hash = hash_tree(*child, hash);
    }
    return hash;
}

std::size_t DebugWindow::tree_signature() const
{
    if (root_ == nullptr) return 0;
    std::size_t hash = 0xcbf29ce484222325ULL;
    hash ^= static_cast<std::size_t>(std::lround(root_->width()));
    hash *= 0x100000001b3ULL;
    hash ^= static_cast<std::size_t>(std::lround(root_->height()));
    hash *= 0x100000001b3ULL;
    hash ^= static_cast<std::size_t>(root_->structure_version());
    hash *= 0x100000001b3ULL;
    // 控件树结构变化由 Node::structure_version 沿祖先传播 O(1) 获取
    return hash;
}

bool DebugWindow::matches_filter(const Node& node) const
{
    if (filter_text_.empty()) return true;
    return contains_ci(node_title(node), filter_text_);
}

DebugWindow::RawNode DebugWindow::make_raw_tree(Node& node) const
{
    RawNode raw;
    raw.node = &node;
    for (const auto& child : node.children()) {
        if (!child || child.get() == window_) continue;
        raw.children.push_back(make_raw_tree(*child));
    }
    return raw;
}

void DebugWindow::compute_matches(RawNode& raw) const
{
    raw.self_match = matches_filter(*raw.node);
    raw.subtree_match = raw.self_match;
    for (auto& child : raw.children) {
        compute_matches(child);
        raw.subtree_match = raw.subtree_match || child.subtree_match;
    }
}

// 把当前树里的折叠状态采集回来（只记可折叠/已折叠的节点）
void DebugWindow::capture_expanded()
{
    if (tree_ == nullptr || !filter_text_.empty()) return;
    collapsed_nodes_.clear();
    const auto walk = [&](const auto& self, const std::vector<TreeNode>& nodes,
                          std::vector<int> base) -> void {
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            std::vector<int> path = base;
            path.push_back(static_cast<int>(i));
            if (!nodes[i].expanded) {
                const auto it = path_nodes_.find(path_key(path));
                if (it != path_nodes_.end() && it->second != nullptr) {
                    collapsed_nodes_.insert(it->second);
                }
            }
            self(self, nodes[i].children, path);
        }
    };
    walk(walk, tree_->roots(), {});
}

void DebugWindow::rebuild_tree(bool capture_expansion)
{
    if (tree_ == nullptr || root_ == nullptr) return;
    if (capture_expansion) capture_expanded();

    RawNode raw = make_raw_tree(*root_);
    compute_matches(raw);

    const bool filtering = !filter_text_.empty();
    path_nodes_.clear();
    node_paths_.clear();

    TreeNode root_tree;
    root_tree.title = std::format("UIRoot  {:.0f}x{:.0f}", root_->width(), root_->height());
    root_tree.expanded = true;
    path_nodes_[path_key({0})] = root_;
    node_paths_[root_] = {0};

    const auto append = [&](const auto& self, const RawNode& source,
                            const std::vector<int>& parent_path, TreeNode& out) -> void {
        int display_index = 0;
        for (const RawNode& child : source.children) {
            if (filtering && !child.subtree_match) continue;
            std::vector<int> path = parent_path;
            path.push_back(display_index++);
            path_nodes_[path_key(path)] = child.node;
            node_paths_[child.node] = path;

            TreeNode child_tree;
            child_tree.title = node_title(*child.node);
            // 默认展开：首次打开就能看到整棵树（否则只有 UIRoot 一行 无内容可滚）
            // 筛选时全部展开 便于看到命中的深层节点
            child_tree.expanded = filtering
                ? !child.children.empty()
                : collapsed_nodes_.count(child.node) == 0;
            self(self, child, path, child_tree);
            out.children.push_back(std::move(child_tree));
        }
    };
    append(append, raw, {0}, root_tree);

    // 结构重建后恢复滚动：offset 与 target 都要带过去
    // 只恢复 offset 会把正在进行的平滑滚动吃掉（target 被 jump_to 拉回当前位置）
    const float scroll = tree_->scroll_offset();
    const float target = tree_->scroll_target();
    std::vector<TreeNode> roots;
    roots.push_back(std::move(root_tree));
    tree_->set_roots(std::move(roots));
    tree_->restore_scroll(scroll, target);
    sync_tree_selection();
    tree_hash_cache_ = tree_signature();
}

void DebugWindow::reveal_target()
{
    if (target_ == nullptr) {
        sync_tree_selection();
        return;
    }
    const auto target_it = node_paths_.find(target_);
    if (target_it != node_paths_.end() && tree_ != nullptr &&
        tree_signature() == tree_hash_cache_) {
        bool all_expanded = true;
        std::vector<int> prefix;
        const std::vector<int>& path = target_it->second;
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            prefix.push_back(path[i]);
            const TreeNode* node = tree_->node_at(prefix);
            if (node == nullptr || !node->expanded) {
                all_expanded = false;
                break;
            }
        }
        if (all_expanded) {
            sync_tree_selection();
            return;
        }
    }
    capture_expanded();
    // 沿父链把路径上所有节点从「折叠集合」里拿出来 保证目标可见
    for (Node* node = target_->parent(); node != nullptr; node = node->parent()) {
        collapsed_nodes_.erase(node);
    }
    collapsed_nodes_.erase(root_);
    rebuild_tree(false);
}

void DebugWindow::sync_tree_selection()
{
    if (tree_ == nullptr) return;
    if (target_ == nullptr) {
        tree_->clear_selection();
        return;
    }
    const auto it = node_paths_.find(target_);
    if (it == node_paths_.end()) {
        tree_->clear_selection();
        return;
    }
    tree_->set_selected_path(it->second, false);
}

void DebugWindow::update_target_info()
{
    update_tree_facts();
    if (target_ == nullptr) {
        if (identity_role_ != nullptr) identity_role_->set_text("-");
        if (identity_label_ != nullptr) identity_label_->set_text("-");
        if (identity_parent_ != nullptr) identity_parent_->set_text("-");
        if (identity_children_ != nullptr) identity_children_->set_text("-");
        if (identity_ptr_ != nullptr) identity_ptr_->set_text("-");
    } else {
        if (identity_role_ != nullptr) {
            identity_role_->set_text(to_string(target_->semantics_role()));
        }
        if (identity_label_ != nullptr) {
            const std::string_view label = target_->semantics_label();
            identity_label_->set_text(label.empty() ? "-" : std::string(label));
        }
        if (identity_parent_ != nullptr) {
            identity_parent_->set_text(target_->parent() != nullptr
                ? node_title(*target_->parent())
                : "none");
        }
        if (identity_children_ != nullptr) {
            const auto path = node_paths_.find(target_);
            const std::size_t depth = path == node_paths_.end() ? 0 : path->second.size();
            identity_children_->set_text(std::format("{} children  depth {}",
                                                     target_->child_count(), depth));
        }
        if (identity_ptr_ != nullptr) {
            identity_ptr_->set_text(std::format(
                "0x{:x}", reinterpret_cast<std::uintptr_t>(target_)));
        }
    }

    if (tree_status_ != nullptr) {
        std::string text = std::format("{} nodes  {} hidden", node_count_, hidden_count_);
        if (!filter_text_.empty()) text += std::format("  filter: {}", filter_text_);
        tree_status_->set_text(std::move(text));
    }
    if (status_ != nullptr) {
        if (target_ == nullptr) {
            status_->set_text(follow_
                ? "Pick hover: move over a widget, or choose a row in the tree"
                : "Follow is off. Select a row in the tree or enable Pick hover.");
        } else {
            status_->set_text(std::format("Target: {}", node_title(*target_)));
        }
    }
}

void DebugWindow::update_properties()
{
    updating_ = true;
    const bool has = target_ != nullptr;
    for (Node* field : editable_) {
        if (field != nullptr && field->is_enabled() != has) field->set_enabled(has);
    }

    const Rect bounds = has ? target_->bounds() : Rect{};
    const glm::vec2 position = has ? target_position() : glm::vec2{0.0f, 0.0f};
    if (pos_x_ != nullptr) pos_x_->set_value(position.x);
    if (pos_y_ != nullptr) pos_y_->set_value(position.y);
    if (size_w_ != nullptr) size_w_->set_value(bounds.size.x);
    if (size_h_ != nullptr) size_h_->set_value(bounds.size.y);
    if (z_ != nullptr) z_->set_value(has ? static_cast<float>(target_->z_index()) : 0.0f);
    if (flex_ != nullptr) flex_->set_value(has ? target_->flex_grow() : 0.0f);
    if (tab_order_ != nullptr) {
        tab_order_->set_value(has ? static_cast<float>(target_->tab_order()) : 0.0f);
    }

    if (pad_ != nullptr) pad_->set_value(has ? target_->padding().left : 0.0f);
    if (margin_ != nullptr) margin_->set_value(has ? target_->margin().left : 0.0f);
    if (min_w_ != nullptr) min_w_->set_value(has ? target_->min_size().x : 0.0f);
    if (min_h_ != nullptr) min_h_->set_value(has ? target_->min_size().y : 0.0f);
    if (max_w_ != nullptr) max_w_->set_value(has ? target_->max_size().x : 0.0f);
    if (max_h_ != nullptr) max_h_->set_value(has ? target_->max_size().y : 0.0f);

    if (visible_ != nullptr) visible_->set_checked(has && target_->visible());
    if (enabled_ != nullptr) enabled_->set_checked(has && target_->is_enabled());
    if (absolute_ != nullptr) absolute_->set_checked(has && target_->absolute());
    if (debug_ != nullptr) debug_->set_checked(has && target_->is_debug());
    if (debug_subtree_ != nullptr) debug_subtree_->set_checked(has && subtree_debug_);
    if (fill_x_ != nullptr) fill_x_->set_checked(has && target_->fill_x());
    if (fill_y_ != nullptr) fill_y_->set_checked(has && target_->fill_y());

    if (box_edges_ != nullptr) {
        if (!has) {
            box_edges_->set_text("-");
        } else {
            const Edges p = target_->padding();
            const Edges m = target_->margin();
            box_edges_->set_text(std::format(
                "padding L{} T{} R{} B{}  margin L{} T{} R{} B{}",
                p.left, p.top, p.right, p.bottom, m.left, m.top, m.right, m.bottom));
        }
    }

    if (state_info_ != nullptr) {
        if (!has) {
            state_info_->set_text("-");
        } else {
            state_info_->set_text(std::format(
                "hovered {}  focused {}  focusable {}  hit-testable {}",
                bool_text(target_->is_hovered()), bool_text(target_->is_focused()),
                bool_text(target_->focusable()), bool_text(target_->hit_testable())));
        }
    }

    if (semantics_info_ != nullptr) {
        if (!has) {
            semantics_info_->set_text("-");
        } else {
            const Semantics semantics = target_->semantics();
            semantics_info_->set_text(std::format(
                "role {}  enabled {}  focused {}  selected {}  checkable {}  expanded {}  editable {}",
                to_string(semantics.role), bool_text(semantics.enabled),
                bool_text(semantics.focused), bool_text(semantics.selected),
                bool_text(semantics.checkable), bool_text(semantics.expanded),
                bool_text(semantics.editable)));
        }
    }
    updating_ = false;
}

void DebugWindow::update_layout_page()
{
    const bool has = target_ != nullptr;
    if (layout_bounds_label_ != nullptr) {
        if (!has) {
            layout_bounds_label_->set_text("bounds: -");
        } else {
            const Rect bounds = target_->bounds();
            layout_bounds_label_->set_text(std::format("bounds: {:.0f},{:.0f}  {:.0f}x{:.0f}",
                                                 bounds.pos.x, bounds.pos.y, bounds.size.x,
                                                 bounds.size.y));
        }
    }
    if (layout_measured_ != nullptr) {
        if (!has) {
            layout_measured_->set_text("measured: -");
        } else {
            const glm::vec2 measured = target_->measure({target_->width(), target_->height()});
            layout_measured_->set_text(
                std::format("measured: {:.0f}x{:.0f}", measured.x, measured.y));
        }
    }
    if (layout_content_ != nullptr) {
        if (!has) {
            layout_content_->set_text("content: -");
        } else {
            const glm::vec2 content = target_->content_extent();
            layout_content_->set_text(std::format(
                "content: {:.0f}x{:.0f}  children {}  clips {}",
                content.x, content.y, target_->children().size(),
                bool_text(target_->clips_children())));
        }
    }
    if (layout_state_ != nullptr) {
        if (!has) {
            layout_state_->set_text("state: -");
        } else {
            const char* display = target_->display() == Node::Display::Flow ? "flow"
                : target_->display() == Node::Display::Positioned        ? "positioned"
                                                                          : "hidden";
            const char* overflow = target_->overflow() == Node::Overflow::Visible ? "visible"
                : target_->overflow() == Node::Overflow::Clip                      ? "clip"
                                                                                   : "scroll";
            layout_state_->set_text(std::format(
                "state: display {}  overflow {}  overflows {}  dirty {}  measure-valid {}  baseline {:.1f}",
                display, overflow, bool_text(target_->content_overflows()),
                bool_text(target_->layout_dirty()), bool_text(target_->measure_valid()),
                target_->baseline_offset()));
        }
    }
    if (layout_spec_ != nullptr) {
        if (!has) {
            layout_spec_->set_text("spec: -");
        } else {
            const auto spec = target_->layout_spec();
            layout_spec_->set_text(std::format(
                "spec: flex {:.2f}  pct {:.2f},{:.2f}  aspect {:.2f}  fill {}x{}  min {},{}  max {},{}   align {}",
                spec.flex_grow, spec.size_percent.x, spec.size_percent.y, spec.aspect_ratio,
                spec.fill_x ? 1 : 0, spec.fill_y ? 1 : 0,
                dim_text(spec.min_size.x), dim_text(spec.min_size.y),
                dim_text(spec.max_size.x), dim_text(spec.max_size.y),
                spec.align ? std::format("{:.2f},{:.2f}", spec.align->x, spec.align->y)
                           : std::string("inherit")));
        }
    }
    if (layout_box_ != nullptr) {
        if (!has) {
            layout_box_->set_text("box: -");
        } else {
            const Edges p = target_->padding();
            const Edges m = target_->margin();
            layout_box_->set_text(std::format(
                "box: padding {:.0f},{:.0f},{:.0f},{:.0f}  margin {:.0f},{:.0f},{:.0f},{:.0f}",
                p.left, p.top, p.right, p.bottom, m.left, m.top, m.right, m.bottom));
        }
    }
    if (layout_semantics_ != nullptr) {
        if (!has) {
            layout_semantics_->set_text("semantics: -");
        } else {
            const Semantics semantics = target_->semantics();
            layout_semantics_->set_text(std::format(
                "semantics: role {}  enabled {}  selected {}  expanded {}  editable {}",
                to_string(semantics.role), bool_text(semantics.enabled),
                bool_text(semantics.selected), bool_text(semantics.expanded),
                bool_text(semantics.editable)));
        }
    }
}

void DebugWindow::update_stats()
{
    update_tree_facts();
    if (stats_ui_ != nullptr) {
        stats_ui_->set_text(std::format("root {:.0f}x{:.0f}  ui scale {:.2f}",
                                        root_ != nullptr ? root_->width() : 0.0f,
                                        root_ != nullptr ? root_->height() : 0.0f, ui_scale_));
    }
    if (stats_theme_ != nullptr) {
        const auto& theme = root_->ui_theme();
        stats_theme_->set_text(std::format(
            "theme {}  density {}  text {:.0f}  control {:.0f}  spacing {:.0f}",
            theme.name != nullptr ? theme.name : "-", density_text(theme.density),
            theme.text_size, theme.control_height, theme.spacing));
    }
    if (stats_tree_ != nullptr) {
        stats_tree_->set_text(std::format(
            "nodes {}  hidden {}  leaves {}  max depth {}", node_count_, hidden_count_,
            leaf_count_, max_depth_));
    }
    if (stats_target_ != nullptr) {
        if (target_ == nullptr) {
            stats_target_->set_text("target: none");
        } else {
            stats_target_->set_text(std::format("target: {} nodes  {}",
                                                target_node_count_, node_title(*target_)));
        }
    }
    if (stats_frame_ != nullptr) {
        stats_frame_->set_text(has_frame_stats_
            ? std::format("frame {:.2f} ms  {:.1f} fps", frame_stats_.frame_time_ms,
                          frame_stats_.fps)
            : "frame stats: not provided");
    }
    if (stats_draw_ != nullptr) {
        if (!has_frame_stats_) {
            stats_draw_->set_text("draw stats: -");
        } else {
            const auto& draw = frame_stats_.draw;
            stats_draw_->set_text(std::format(
                "draws {}  batches {}  vertices {}  indices {}  clipped {}",
                draw.draw_calls, draw.batches, draw.vertices, draw.indices,
                draw.clipped_batches));
        }
    }
}

void DebugWindow::update_tree_facts()
{
    const std::uint64_t version = root_ != nullptr ? root_->structure_version() : 0;
    if (tree_facts_valid_ && tree_facts_version_ == version && tree_facts_target_ == target_) {
        return;
    }
    node_count_ = 0;
    hidden_count_ = 0;
    leaf_count_ = 0;
    max_depth_ = 0;
    target_node_count_ = 0;
    if (root_ != nullptr) {
        Counts counts;
        count_nodes(*root_, window_, 0, counts);
        node_count_ = counts.nodes;
        hidden_count_ = counts.hidden;
        leaf_count_ = counts.leaves;
        max_depth_ = counts.depth;
    }
    if (target_ != nullptr) target_node_count_ = count_subtree(*target_, window_);
    tree_facts_version_ = version;
    tree_facts_target_ = target_;
    tree_facts_valid_ = true;
}

void DebugWindow::apply_text_options()
{
    if (glyph_boxes_ == nullptr || line_box_ == nullptr || baseline_ == nullptr
        || advance_ == nullptr) {
        return;
    }

    graphics::TextDebugOptions options;
    options.glyph_boxes = glyph_boxes_->checked();
    options.line_box = line_box_->checked();
    options.baseline = baseline_->checked();
    options.advance = advance_->checked();
    if (text_color_ != nullptr) options.color = text_color_->value();
    if (text_thickness_ != nullptr) options.thickness = text_thickness_->value();

    const bool all = apply_all_ != nullptr && apply_all_->checked();
    Node* scope = all ? root_ : target_;
    if (scope == nullptr) {
        if (text_status_ != nullptr) {
            text_status_->set_text("text debug: select a target or enable Apply to all UI");
        }
        return;
    }

    text_debug_active_ = options.any();
    apply_text_debug_recursive(*scope, window_, options);
    if (text_status_ != nullptr) {
        text_status_->set_text(std::format("text debug: {}  scope: {}",
                                           text_debug_active_ ? "on" : "off",
                                           all ? "all UI" : "target subtree"));
    }
}

void DebugWindow::update(UISystem& uisys, float dt)
{
    if (window_ == nullptr || !window_->visible()) return;
    uisys_ = &uisys;
    ui_scale_ = uisys.ui_scale();

    if (target_ != nullptr) {
        const bool still_in_tree =
            !target_token_.expired() && input::is_in_tree(root_, target_);
        if (!still_in_tree || is_own(target_)) {
            set_target_internal(nullptr, false, false);
        }
    }

    const std::size_t signature = tree_signature();
    if (signature != tree_hash_cache_) {
        rebuild_tree(true);
        update_target_info();
        update_properties();
        update_layout_page();
    }

    Node* hovered_node = uisys.hovered();
    if (hovered_node != nullptr && hovered_node != root_ && !is_own(hovered_node)) {
        if (follow_) {
            if (hovered_node == hover_candidate_) {
                hover_time_ += std::max(0.0f, dt);
            } else {
                hover_candidate_ = hovered_node;
                hover_time_ = 0.0f;
            }
            if (hover_time_ >= hover_delay_ && target_ != hovered_node) {
                set_target_internal(hovered_node, true, false);
            }
        }
    } else {
        hover_candidate_ = nullptr;
        hover_time_ = 0.0f;
    }

    pages_timer_ += std::max(0.0f, dt);
    if (pages_timer_ >= 0.1f) {
        pages_timer_ = 0.0f;
        update_target_info();
        update_properties();
        update_layout_page();
    }

    stats_timer_ += std::max(0.0f, dt);
    if (stats_timer_ >= 0.25f) {
        stats_timer_ = 0.0f;
        update_stats();
    }
}
} // namespace xel::ui
