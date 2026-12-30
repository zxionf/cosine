#pragma once

#include "analysis.hpp"

#include "ui/geom/rect.hpp"
#include "ui/node.hpp"

#include <array>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

namespace dep_graph
{
class GraphCanvas final : public xel::ui::Node
{
public:
    enum class LayoutMode
    {
        Clusters,
        Layers,
        Files,
        FileLayers,
        Focus,
    };

    struct EdgeSelection
    {
        int include_index = -1;
        int from_file = -1;
        int to_file = -1;
        int count = 0;
        int unused = 0;
        std::string from_label;
        std::string to_label;
    };

    GraphCanvas();

    void set_result(const AnalysisResult* result, bool preserve_view = false);
    void refresh_result();
    void set_layout_mode(LayoutMode mode);
    LayoutMode layout_mode() const { return mode_; }
    void set_search(std::string query);
    void set_context_dir(std::string path) { context_dir_ = std::move(path); }
    void set_show_all_edges(bool show) { show_all_edges_ = show; }
    bool show_all_edges() const { return show_all_edges_; }
    void set_show_aggregate_edges(bool show);
    bool show_aggregate_edges() const { return aggregate_edges_; }
    void set_curved_edges(bool curved) { curved_edges_ = curved; }
    bool curved_edges() const { return curved_edges_; }
    void set_show_arrows(bool show) { show_arrows_ = show; }
    void set_show_labels(bool show) { show_labels_ = show; }
    void set_dim_unrelated(bool dim) { dim_unrelated_ = dim; }
    bool focus_first_match();
    bool focus_next_match(bool forward);
    void fit_visible();
    void clear_pinned_positions();
    bool has_pinned_positions() const { return !pinned_positions_.empty(); }
    void set_cluster_collapsed(const std::string& key, bool collapsed);
    bool cluster_collapsed(const std::string& key) const
    {
        return collapsed_clusters_.count(key) > 0;
    }
    void set_selected_file(int file_id);
    int selected_file() const { return selected_file_; }
    const std::string& selected_cluster() const { return selected_cluster_; }
    void clear_edge_selection();
    bool has_edge_selection() const { return selected_edge_ >= 0; }
    bool select_include_edge(int include_index);
    void set_on_select(std::function<void(int)> handler) { on_select_ = std::move(handler); }
    void set_on_cluster_selected(std::function<void(const std::string&)> handler)
    {
        on_cluster_selected_ = std::move(handler);
    }
    void set_on_cluster_activate(std::function<void(const std::string&)> handler)
    {
        on_cluster_activate_ = std::move(handler);
    }
    void set_on_edge_select(std::function<void(const EdgeSelection&)> handler)
    {
        on_edge_select_ = std::move(handler);
    }
    void set_on_breadcrumb_activate(std::function<void(const std::string&)> handler)
    {
        on_breadcrumb_activate_ = std::move(handler);
    }

    void fit();
    void focus_file(int file_id);
    int item_count() const { return static_cast<int>(items_.size()); }
    int edge_count() const { return static_cast<int>(edges_.size()); }
    int item_file_id(int index) const;
    glm::vec2 item_center_view(int index) const;
    int hit_item_at(glm::vec2 view_pos) const;
    int hit_edge_at(glm::vec2 view_pos) const;

    glm::vec2 measure(glm::vec2 constraints) override;
    void arrange(xel::ui::Rect slot) override;
    void paint(xel::ui::PaintContext& ctx) const override;

    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_double_click(glm::vec2 pos, int button) override;
    void on_mouse_leave() override;
    bool on_key_down(xel::event::KeyCode key, xel::event::Modifier mods) override;
    bool focusable() const override { return true; }

private:
    struct Item
    {
        int file_id = -1;
        std::string cluster_key;
        std::string label;
        std::string full_label;
        xel::ui::Rect rect; // world-space
        int unused = 0;
        bool cycle = false;
        bool header = false;
        bool matches_search = true;
        bool aggregate = false;
        bool collapsed = false;
        int file_count = 0;
        int incoming_edges = 0;
        int outgoing_edges = 0;
    };

    struct ClusterBox
    {
        std::string key;
        xel::ui::Rect rect;
        int count = 0;
        int unused = 0;
        int incoming_edges = 0;
        int outgoing_edges = 0;
        bool cycle = false;
    };

    struct LayerBand
    {
        std::string label;
        xel::ui::Rect rect;
    };

    struct ColumnBand
    {
        std::string label;
        xel::ui::Rect rect;
    };

    struct BreadcrumbHit
    {
        std::string label;
        std::string path;
        xel::ui::Rect rect;
    };

    struct DrawEdge
    {
        int from = -1;
        int to = -1;
        int count = 1;
        int unused = 0;
        int include_index = -1;
    };

    struct EdgePath
    {
        std::array<glm::vec2, 11> points{};
        int count = 0;
    };

    void rebuild_layout();
    void rebuild_cluster_layout();
    void rebuild_layer_layout();
    void rebuild_file_layout();
    void rebuild_file_layers_layout();
    void rebuild_focus_layout();
    void toggle_cluster_collapsed(const std::string& key);
    std::vector<std::pair<std::string, std::string>> breadcrumb_segments() const;
    std::vector<BreadcrumbHit> breadcrumb_hits() const;
    xel::ui::Rect breadcrumb_bar_rect() const;
    void reset_fit();
    void apply_zoom_at(glm::vec2 view_pos, float factor);
    int selected_item_index() const;
    bool edge_is_drawable(const DrawEdge& edge, int selected_item, int hovered_item) const;
    EdgePath edge_path(int edge_index) const;
    bool cluster_rect_for_item(const Item& item, xel::ui::Rect& rect) const;
    std::string item_pin_key(const Item& item) const;
    void apply_pinned_positions();
    void recompute_world_bounds();
    void center_on_item(int index, int file_id, const std::string& cluster_key);
    xel::ui::Rect minimap_rect() const;
    void minimap_transform(float& scale, glm::vec2& offset) const;
    bool minimap_to_world(glm::vec2 view_pos, glm::vec2& world) const;
    EdgeSelection make_edge_selection(int edge_index) const;
    void select_edge(int edge_index);
    bool point_in_world_item(glm::vec2 world, int& index) const;
    bool point_on_world_edge(glm::vec2 world, int& index) const;
    glm::vec2 world_to_view(glm::vec2 world) const;
    glm::vec2 view_to_world(glm::vec2 view) const;
    xel::ui::Rect world_rect_to_view(const xel::ui::Rect& rect) const;
    std::string cluster_key_for(const std::string& rel_path) const;
    void draw_text(xel::ui::PaintContext& ctx, glm::vec2 pos, float size, const std::string& text,
                   glm::vec4 color, const xel::ui::Rect& clip) const;

    const AnalysisResult* result_ = nullptr;
    LayoutMode mode_ = LayoutMode::Clusters;
    std::string search_;
    bool show_all_edges_ = false;
    bool aggregate_edges_ = false;
    bool curved_edges_ = false;
    bool show_arrows_ = true;
    bool show_labels_ = true;
    bool dim_unrelated_ = true;
    int selected_file_ = -1;
    std::string selected_cluster_;
    int hovered_item_ = -1;
    int hovered_edge_ = -1;
    int selected_edge_ = -1;

    std::vector<Item> items_;
    std::vector<ClusterBox> cluster_boxes_;
    std::vector<LayerBand> layer_bands_;
    std::vector<ColumnBand> column_bands_;
    std::vector<DrawEdge> edges_;
    std::unordered_map<int, int> file_to_item_;
    std::set<std::string> collapsed_clusters_;
    std::string context_dir_;
    glm::vec2 world_min_{0.0f, 0.0f};
    glm::vec2 world_max_{0.0f, 0.0f};
    bool fit_pending_ = true;
    bool needs_layout_ = true;
    bool focus_center_valid_ = false;
    glm::vec2 focus_center_world_{0.0f, 0.0f};
    std::unordered_map<std::string, glm::vec2> pinned_positions_;

    float zoom_ = 1.0f;
    glm::vec2 pan_{0.0f, 0.0f};
    bool panning_ = false;
    glm::vec2 pan_start_{0.0f, 0.0f};
    glm::vec2 pan_origin_{0.0f, 0.0f};
    bool minimap_dragging_ = false;
    int dragging_item_ = -1;
    bool dragging_moved_ = false;
    glm::vec2 drag_start_{0.0f, 0.0f};
    glm::vec2 drag_origin_{0.0f, 0.0f};
    glm::vec2 hover_pos_{0.0f, 0.0f};

    std::function<void(int)> on_select_;
    std::function<void(const std::string&)> on_cluster_selected_;
    std::function<void(const std::string&)> on_cluster_activate_;
    std::function<void(const EdgeSelection&)> on_edge_select_;
    std::function<void(const std::string&)> on_breadcrumb_activate_;
};
} // namespace dep_graph
