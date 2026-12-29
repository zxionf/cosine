#pragma once

#include "graphics/frame_stats.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <cstdint>

namespace xel::ui
{
class Node;
class UIRoot;
class UISystem;
class Window;
class Splitter;
class TreeView;
class TabView;
class TextInput;
class Checkbox;
class DragFloat;
class Label;
class ColorInput;

// Reusable UI debug window.
// The left side is the widget tree. The right side has inspector, layout, text and stats pages.
// The target follows hover by default and can be locked from the tree. Property edits write
// directly to the target Node.
class DebugWindow
{
public:
    struct Options
    {
        std::string title = "UI Debug";
        glm::vec2 position{80.0f, 80.0f};
        glm::vec2 size{780.0f, 560.0f};
        bool visible = false;
        bool follow_hover = true;
        float hover_delay = 0.12f;
    };

    explicit DebugWindow(UIRoot& root);
    DebugWindow(UIRoot& root, Options options);
    ~DebugWindow();

    DebugWindow(const DebugWindow&) = delete;
    DebugWindow& operator=(const DebugWindow&) = delete;

    void show();
    void hide();
    void toggle();
    bool visible() const;

    void set_target(Node* node);
    Node* target() const { return target_; }

    void set_follow_hover(bool follow);
    bool follow_hover() const { return follow_; }

    void set_filter(std::string text);
    void set_active_tab(int index);
    int active_tab() const;
    const std::string& filter() const { return filter_text_; }
    // Rebuild the tree and refresh all pages after external changes.
    void refresh();

    // Call after UISystem has processed input.
    void update(UISystem& uisys, float dt);
    // Optional: let the host feed renderer stats into the Stats page.
    void set_frame_stats(const graphics::FrameStats& stats);

    Window* window() const { return window_; }
    TreeView* tree_view() const { return tree_; }
    TabView* tabs() const { return tabs_; }
    TextInput* filter_input() const { return filter_; }

private:
    struct RawNode
    {
        Node* node = nullptr;
        std::vector<RawNode> children;
        bool self_match = true;
        bool subtree_match = true;
    };

    void build();
    void build_inspector_page();
    void build_layout_page();
    void build_text_page();
    void build_stats_page();

    RawNode make_raw_tree(Node& node) const;
    void compute_matches(RawNode& raw) const;
    void rebuild_tree(bool capture_expansion = true);
    void capture_expanded();
    void sync_tree_selection();
    void reveal_target();

    void set_target_internal(Node* node, bool reveal, bool stop_follow);
    void update_target_info();
    void update_properties();
    void update_layout_page();
    void update_stats();
    void update_tree_facts();
    void apply_text_options();
    void apply_position(glm::vec2 position);
    void apply_size(glm::vec2 size);
    glm::vec2 target_position() const;
    void touch(Node* node) const;
    bool is_own(const Node* node) const;
    bool matches_filter(const Node& node) const;

    std::size_t tree_signature() const;
    std::size_t hash_tree(const Node& node, std::size_t hash) const;

    static std::string node_title(const Node& node);
    static std::string path_key(const std::vector<int>& path);
    static std::string shorten(std::string_view text, std::size_t max_codepoints);

    UISystem* uisys_ = nullptr;
    UIRoot* root_ = nullptr;
    std::weak_ptr<const bool> root_alive_;
    Window* window_ = nullptr;
    Splitter* splitter_ = nullptr;
    TreeView* tree_ = nullptr;
    TabView* tabs_ = nullptr;
    TextInput* filter_ = nullptr;
    Checkbox* follow_box_ = nullptr;
    Label* tree_status_ = nullptr;
    Label* status_ = nullptr;

    Node* target_ = nullptr;
    std::weak_ptr<const bool> target_token_;
    Node* hover_candidate_ = nullptr;
    float hover_time_ = 0.0f;
    float hover_delay_ = 0.12f;
    bool follow_ = true;
    bool updating_ = false;
    bool subtree_debug_ = false;
    float pages_timer_ = 0.1f;
    float stats_timer_ = 0.0f;
    float ui_scale_ = 1.0f;
    bool has_frame_stats_ = false;
    bool tree_facts_valid_ = false;
    std::uint64_t tree_facts_version_ = 0;
    Node* tree_facts_target_ = nullptr;
    graphics::FrameStats frame_stats_{};
    std::size_t node_count_ = 0;
    std::size_t hidden_count_ = 0;
    std::size_t leaf_count_ = 0;
    std::size_t max_depth_ = 0;
    std::size_t target_node_count_ = 0;

    std::string filter_text_;
    std::size_t tree_hash_cache_ = 0;
    // 展开状态：记录「用户显式折叠过」的节点
    // 默认展开（否则首次打开只有 UIRoot 一行 整个列表无内容可滚）
    // 用折叠集合而不是展开集合：新出现的节点默认也是展开的
    std::unordered_set<const Node*> collapsed_nodes_;
    std::unordered_map<std::string, Node*> path_nodes_;
    std::unordered_map<const Node*, std::vector<int>> node_paths_;

    std::vector<Node*> editable_;

    // Inspector
    Label* identity_role_ = nullptr;
    Label* identity_label_ = nullptr;
    Label* identity_parent_ = nullptr;
    Label* identity_children_ = nullptr;
    Label* identity_ptr_ = nullptr;
    DragFloat* pos_x_ = nullptr;
    DragFloat* pos_y_ = nullptr;
    DragFloat* size_w_ = nullptr;
    DragFloat* size_h_ = nullptr;
    DragFloat* z_ = nullptr;
    DragFloat* flex_ = nullptr;
    DragFloat* tab_order_ = nullptr;
    DragFloat* pad_ = nullptr;
    DragFloat* margin_ = nullptr;
    DragFloat* min_w_ = nullptr;
    DragFloat* min_h_ = nullptr;
    DragFloat* max_w_ = nullptr;
    DragFloat* max_h_ = nullptr;
    Checkbox* visible_ = nullptr;
    Checkbox* enabled_ = nullptr;
    Checkbox* absolute_ = nullptr;
    Checkbox* debug_ = nullptr;
    Checkbox* debug_subtree_ = nullptr;
    Checkbox* fill_x_ = nullptr;
    Checkbox* fill_y_ = nullptr;
    Label* box_edges_ = nullptr;
    Label* state_info_ = nullptr;
    Label* semantics_info_ = nullptr;

    // Layout
    Label* layout_bounds_label_ = nullptr;
    Label* layout_measured_ = nullptr;
    Label* layout_content_ = nullptr;
    Label* layout_state_ = nullptr;
    Label* layout_spec_ = nullptr;
    Label* layout_box_ = nullptr;
    Label* layout_semantics_ = nullptr;

    // Text
    Checkbox* glyph_boxes_ = nullptr;
    Checkbox* line_box_ = nullptr;
    Checkbox* baseline_ = nullptr;
    Checkbox* advance_ = nullptr;
    Checkbox* apply_all_ = nullptr;
    ColorInput* text_color_ = nullptr;
    DragFloat* text_thickness_ = nullptr;
    Label* text_status_ = nullptr;
    bool text_debug_active_ = false;

    // Stats
    Label* stats_ui_ = nullptr;
    Label* stats_tree_ = nullptr;
    Label* stats_target_ = nullptr;
    Label* stats_theme_ = nullptr;
    Label* stats_frame_ = nullptr;
    Label* stats_draw_ = nullptr;
};
} // namespace xel::ui
