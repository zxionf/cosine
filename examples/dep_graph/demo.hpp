#pragma once

#include "analysis.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace xel::ui
{
class UIRoot;
class UISystem;
class Button;
class Checkbox;
class TextInput;
class Label;
class ScrollPanel;
class Vbox;
}

namespace dep_graph
{
class GraphCanvas;
struct WorkerState;

class DepGraphDemo
{
public:
    explicit DepGraphDemo(xel::ui::UIRoot& root, xel::ui::UISystem* uisys = nullptr);
    ~DepGraphDemo();

    DepGraphDemo(const DepGraphDemo&) = delete;
    DepGraphDemo& operator=(const DepGraphDemo&) = delete;

    void update(float dt);
    void start_analysis();
    void start_semantic_scan(bool selected_only);

    bool analysis_ready() const { return current_result_ != nullptr; }
    const AnalysisResult* result() const { return current_result_.get(); }
    bool select_file_by_path(const std::string& rel_path);
    bool focus_file_by_path(const std::string& rel_path);
    void focus_selected_file();
    void fit_visible_view();
    void reset_layout_positions();
    bool focus_next_search_match(bool forward);
    void show_layer_view();
    void show_file_layers_view();
    void set_aggregate_edges(bool on);
    void set_curved_edges(bool on);
    void navigate_path(const std::string& path);
    bool set_cluster_collapsed(const std::string& key, bool collapsed);
    bool cluster_collapsed(const std::string& key) const;
    bool select_edge_by_include_index(int include_index);
    bool has_edge_selection() const { return selected_edge_.active; }
    bool semantic_done() const { return semantic_done_; }
    int last_semantic_cache_hits() const { return last_semantic_cache_hits_; }

private:
    struct SemanticCacheEntry
    {
        std::uint64_t stamp = 0;
        std::vector<SemanticUnusedHit> hits;
    };

    struct SelectedEdgeInfo
    {
        bool active = false;
        int include_index = -1;
        int from_file = -1;
        int to_file = -1;
        int count = 0;
        int unused = 0;
        std::string from_label;
        std::string to_label;
    };

    void poll_worker();
    void update_summary();
    void update_buttons();
    void update_clang_status(const std::string& error, const std::string& tool,
                             bool attempted, bool ok, bool cancelled);
    void rebuild_details();
    std::vector<std::string> active_excludes() const;
    void reset_excludes();
    void select_file(int file_id, bool focus);
    void set_selected_cluster(const std::string& key);
    bool selected_is_source() const;

    xel::ui::UIRoot* root_ = nullptr;
    xel::ui::UISystem* uisys_ = nullptr;
    xel::ui::Button* analyze_button_ = nullptr;
    xel::ui::Button* cancel_button_ = nullptr;
    xel::ui::Button* run_unused_button_ = nullptr;
    xel::ui::Button* run_selected_button_ = nullptr;
    xel::ui::Button* fit_button_ = nullptr;
    xel::ui::Button* focus_selected_button_ = nullptr;
    xel::ui::Button* fit_visible_button_ = nullptr;
    xel::ui::Button* reset_layout_button_ = nullptr;
    xel::ui::Checkbox* file_view_box_ = nullptr;
    xel::ui::Checkbox* file_layers_box_ = nullptr;
    xel::ui::Checkbox* layer_box_ = nullptr;
    xel::ui::Checkbox* focus_box_ = nullptr;
    xel::ui::Checkbox* all_edges_box_ = nullptr;
    xel::ui::Checkbox* aggregate_box_ = nullptr;
    xel::ui::Checkbox* curved_box_ = nullptr;
    xel::ui::Checkbox* arrows_box_ = nullptr;
    xel::ui::Checkbox* labels_box_ = nullptr;
    xel::ui::Checkbox* dim_box_ = nullptr;
    xel::ui::TextInput* search_input_ = nullptr;
    xel::ui::TextInput* exclude_input_ = nullptr;
    xel::ui::TextInput* build_dir_input_ = nullptr;
    xel::ui::TextInput* clang_path_input_ = nullptr;
    xel::ui::Label* summary_label_ = nullptr;
    xel::ui::Label* clang_status_label_ = nullptr;
    xel::ui::Label* footer_label_ = nullptr;
    xel::ui::ScrollPanel* left_panel_ = nullptr;
    xel::ui::ScrollPanel* right_panel_ = nullptr;
    GraphCanvas* graph_ = nullptr;

    std::unordered_map<std::string, SemanticCacheEntry> semantic_cache_;

    std::shared_ptr<AnalysisResult> current_result_;
    std::shared_ptr<WorkerState> state_;
    std::shared_ptr<std::atomic_bool> cancel_;
    std::thread worker_;
    const AnalysisResult* graph_result_ = nullptr;

    int selected_file_ = -1;
    std::string selected_cluster_;
    SelectedEdgeInfo selected_edge_;
    bool details_dirty_ = true;
    int last_revision_ = -1;
    int last_semantic_cache_hits_ = 0;
    bool semantic_done_ = false;
    std::string last_clang_text_;
    std::string last_footer_;
    bool worker_was_running_ = false;
};
} // namespace dep_graph
