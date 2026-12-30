#pragma once

#include "analysis.hpp"

#include "ui/geom/rect.hpp"
#include "ui/node.hpp"

#include <functional>
#include <string>
#include <unordered_map>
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
        Files,
    };

    GraphCanvas();

    void set_result(const AnalysisResult* result, bool preserve_view = false);
    void refresh_result();
    void set_layout_mode(LayoutMode mode);
    LayoutMode layout_mode() const { return mode_; }
    void set_search(std::string query);
    void set_show_all_edges(bool show) { show_all_edges_ = show; }
    bool show_all_edges() const { return show_all_edges_; }
    void set_show_arrows(bool show) { show_arrows_ = show; }
    void set_show_labels(bool show) { show_labels_ = show; }
    void set_dim_unrelated(bool dim) { dim_unrelated_ = dim; }
    void focus_first_match();
    void set_selected_file(int file_id);
    int selected_file() const { return selected_file_; }
    const std::string& selected_cluster() const { return selected_cluster_; }
    void set_on_select(std::function<void(int)> handler) { on_select_ = std::move(handler); }
    void set_on_cluster_selected(std::function<void(const std::string&)> handler)
    {
        on_cluster_selected_ = std::move(handler);
    }
    void set_on_cluster_activate(std::function<void(const std::string&)> handler)
    {
        on_cluster_activate_ = std::move(handler);
    }

    void fit();
    void focus_file(int file_id);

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
    };

    struct ClusterBox
    {
        std::string key;
        xel::ui::Rect rect;
        int count = 0;
        int unused = 0;
    };

    struct DrawEdge
    {
        int from = -1;
        int to = -1;
        int count = 1;
        int unused = 0;
    };

    void rebuild_layout();
    void rebuild_cluster_layout();
    void rebuild_file_layout();
    void reset_fit();
    void apply_zoom_at(glm::vec2 view_pos, float factor);
    bool point_in_world_item(glm::vec2 world, int& index) const;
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
    bool show_arrows_ = true;
    bool show_labels_ = true;
    bool dim_unrelated_ = true;
    int selected_file_ = -1;
    std::string selected_cluster_;
    int hovered_item_ = -1;

    std::vector<Item> items_;
    std::vector<ClusterBox> cluster_boxes_;
    std::vector<DrawEdge> edges_;
    std::unordered_map<int, int> file_to_item_;
    glm::vec2 world_min_{0.0f, 0.0f};
    glm::vec2 world_max_{0.0f, 0.0f};
    bool fit_pending_ = true;
    bool needs_layout_ = true;

    float zoom_ = 1.0f;
    glm::vec2 pan_{0.0f, 0.0f};
    bool panning_ = false;
    glm::vec2 pan_start_{0.0f, 0.0f};
    glm::vec2 pan_origin_{0.0f, 0.0f};
    glm::vec2 hover_pos_{0.0f, 0.0f};

    std::function<void(int)> on_select_;
    std::function<void(const std::string&)> on_cluster_selected_;
    std::function<void(const std::string&)> on_cluster_activate_;
};
} // namespace dep_graph
