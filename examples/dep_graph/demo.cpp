#include "demo.hpp"

#include "analysis.hpp"
#include "clang_backend.hpp"
#include "graph_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/geom/rect.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"
#include "events/event.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dep_graph
{
namespace ui = xel::ui;
namespace graphics = xel::graphics;

struct CacheUpdate
{
    std::string source_rel;
    std::uint64_t stamp = 0;
    std::vector<SemanticUnusedHit> hits;
};

struct WorkerState
{
    std::mutex mutex;
    std::shared_ptr<AnalysisResult> result;
    std::string status;
    std::string clang_error;
    std::string clang_tool;
    std::vector<std::string> warnings;
    std::vector<CacheUpdate> cache_updates;
    int processed = 0;
    int total = 0;
    int cache_hits = 0;
    int cache_misses = 0;
    int revision = 0;
    bool running = true;
    bool finished = false;
    bool semantic_only = false;
    bool structural_ready = false;
    bool semantic_attempted = false;
    bool semantic_ok = false;
    bool semantic_cancelled = false;
};

namespace
{
namespace fs = std::filesystem;

std::string trim_copy(const std::string& text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

std::vector<std::string> split_lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines)
{
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) out.push_back('\n');
        out += lines[i];
    }
    return out;
}

std::string truncate_label(const std::string& text, std::size_t max_chars)
{
    if (text.size() <= max_chars) return text;
    if (max_chars <= 2) return text.substr(0, max_chars);
    return text.substr(0, max_chars - 1) + "…";
}

uint64_t hash_mix(uint64_t& hash, uint64_t value)
{
    hash ^= value;
    hash *= 1099511628211ull;
    return hash;
}

uint64_t file_signature(const fs::path& path)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    uint64_t sig = ec ? 0 : static_cast<uint64_t>(size);
    ec.clear();
    const auto time = fs::last_write_time(path, ec);
    const int64_t ticks = ec ? 0 : static_cast<int64_t>(time.time_since_epoch().count());
    hash_mix(sig, static_cast<uint64_t>(ticks));
    return sig;
}

class DepShellLayout final : public xel::ui::Node
{
public:
    DepShellLayout(std::unique_ptr<xel::ui::Node> header, std::unique_ptr<xel::ui::Node> left,
                   std::unique_ptr<xel::ui::Node> center, std::unique_ptr<xel::ui::Node> right,
                   std::unique_ptr<xel::ui::Node> footer)
    {
        header_ = header.get();
        left_ = left.get();
        center_ = center.get();
        right_ = right.get();
        footer_ = footer.get();
        adopt(std::move(header));
        adopt(std::move(left));
        adopt(std::move(center));
        adopt(std::move(right));
        adopt(std::move(footer));
        set_fill(true, true);
        set_min_size({480.0f, 320.0f});
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        const float w = std::isfinite(constraints.x) && constraints.x > 0.0f ? constraints.x : 1280.0f;
        const float h = std::isfinite(constraints.y) && constraints.y > 0.0f ? constraints.y : 840.0f;
        return clamp_size({w, h});
    }

    void arrange(xel::ui::Rect slot) override
    {
        set_geometry(slot);
        const float header_h = 44.0f;
        const float footer_h = 26.0f;
        const float body_h = std::max(1.0f, slot.size.y - header_h - footer_h);
        const float left_w = std::clamp(slot.size.x * 0.23f, 250.0f, 320.0f);
        const float right_w = std::clamp(slot.size.x * 0.31f, 300.0f, 420.0f);
        const float center_w = std::max(120.0f, slot.size.x - left_w - right_w);
        header_->arrange({{slot.pos.x, slot.pos.y}, {slot.size.x, header_h}});
        left_->arrange({{slot.pos.x, slot.pos.y + header_h}, {left_w, body_h}});
        center_->arrange({{slot.pos.x + left_w, slot.pos.y + header_h}, {center_w, body_h}});
        right_->arrange({{slot.pos.x + left_w + center_w, slot.pos.y + header_h}, {right_w, body_h}});
        footer_->arrange({{slot.pos.x, slot.pos.y + header_h + body_h}, {slot.size.x, footer_h}});
    }

    void paint(xel::ui::PaintContext& ctx) const override
    {
        xel::graphics::DrawList& list = ctx.list;
        const auto& theme = ctx.theme;
        const xel::ui::Rect view{bounds_.pos, bounds_.size};
        xel::graphics::draw_rect(list, {view.pos.x, view.pos.y, view.size.x, view.size.y}, theme.window_bg);
        xel::graphics::draw_rect(list, {view.pos.x, view.pos.y, view.size.x, 44.0f}, theme.panel_bg);
        xel::graphics::draw_rect(list, {view.pos.x, view.pos.y + 43.0f, view.size.x, 1.0f}, theme.panel_border);
        xel::graphics::draw_rect(list, {view.pos.x, view.pos.y + view.size.y - 26.0f, view.size.x, 26.0f},
                                 theme.panel_bg);
        xel::graphics::draw_rect(list, {view.pos.x, view.pos.y + view.size.y - 26.0f, view.size.x, 1.0f},
                                 theme.panel_border);
        header_->append_to(list);
        left_->append_to(list);
        center_->append_to(list);
        right_->append_to(list);
        footer_->append_to(list);
    }

private:
    xel::ui::Node* header_ = nullptr;
    xel::ui::Node* left_ = nullptr;
    xel::ui::Node* center_ = nullptr;
    xel::ui::Node* right_ = nullptr;
    xel::ui::Node* footer_ = nullptr;
};

struct ReportRow
{
    enum class Kind
    {
        Title,
        Text,
        Link,
        Muted,
        Warning,
    };
    Kind kind = Kind::Text;
    std::string text;
    int file_id = -1;
    float height = 22.0f;
};

class ReportView final : public xel::ui::Node
{
public:
    ReportView() = default;

    void set_width(float width)
    {
        width_ = std::max(120.0f, width);
        set_preferred_size({width_, total_height_});
        mark_layout_dirty();
    }

    void set_rows(std::vector<ReportRow> rows, std::function<void(int)> on_file)
    {
        rows_ = std::move(rows);
        on_file_ = std::move(on_file);
        hovered_ = -1;
        total_height_ = 8.0f;
        for (const ReportRow& row : rows_) total_height_ += row.height;
        total_height_ += 8.0f;
        set_preferred_size({width_, total_height_});
        mark_layout_dirty();
    }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        float w = width_;
        if (std::isfinite(constraints.x) && constraints.x > 0.0f) w = std::min(w, constraints.x);
        return clamp_size({w, std::max(24.0f, total_height_)});
    }

    void arrange(xel::ui::Rect slot) override
    {
        set_geometry(slot);
    }

    void paint(xel::ui::PaintContext& ctx) const override
    {
        const xel::ui::Rect bounds{bounds_.pos, bounds_.size};
        const glm::vec4 clip4 = ctx.list.current_clip();
        const xel::ui::Rect clip{glm::vec2{clip4.x, clip4.y}, glm::vec2{clip4.z, clip4.w}};
        const auto& theme = ctx.theme;
        float y = bounds_.pos.y + 4.0f;
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const ReportRow& row = rows_[static_cast<std::size_t>(i)];
            const float top = y;
            const float bottom = y + row.height;
            y = bottom;
            if (bottom < clip.top() || top > clip.bottom()) continue;
            if (i == hovered_ && row.file_id >= 0) {
                xel::graphics::draw_rect(ctx.list,
                                         {bounds_.pos.x + 2.0f, top, std::max(0.0f, bounds_.size.x - 4.0f), row.height},
                                         theme.selection_bg);
            }
            glm::vec4 color = theme.text;
            switch (row.kind) {
                case ReportRow::Kind::Title: color = theme.accent_text; break;
                case ReportRow::Kind::Link: color = theme.text; break;
                case ReportRow::Kind::Muted: color = theme.text_muted; break;
                case ReportRow::Kind::Warning: color = ui::srgb_hex(0xD86464); break;
                case ReportRow::Kind::Text: default: break;
            }
            const float size = row.kind == ReportRow::Kind::Title ? 14.0f : 12.0f;
            if (ctx.atlas != nullptr && !row.text.empty()) {
                const xel::ui::Rect row_clip{{bounds_.pos.x, top}, {bounds_.size.x, row.height}};
                const xel::ui::Rect c = row_clip.intersect(clip);
                if (c.size.x > 0.0f && c.size.y > 0.0f) {
                    const xel::graphics::TextClip tc{c.pos.x, c.pos.y, c.pos.x + c.size.x,
                                                      c.pos.y + c.size.y};
                    ctx.atlas->append_text(ctx.list, bounds_.pos.x + 8.0f, top + 3.0f, size,
                                           row.text, color, tc);
                }
            }
        }
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        const int index = row_at(pos);
        if (hovered_ == index) return false;
        hovered_ = index;
        return false;
    }

    void on_mouse_leave() override { hovered_ = -1; }

    bool on_click(glm::vec2 pos, int button) override
    {
        if (button != 0) return false;
        const int index = row_at(pos);
        if (index < 0 || index >= static_cast<int>(rows_.size())) return false;
        const ReportRow& row = rows_[static_cast<std::size_t>(index)];
        if (row.file_id >= 0 && on_file_) {
            on_file_(row.file_id);
            return true;
        }
        return false;
    }

private:
    int row_at(glm::vec2 pos) const
    {
        if (!bounds_.contains(pos)) return -1;
        float y = bounds_.pos.y + 4.0f;
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const ReportRow& row = rows_[static_cast<std::size_t>(i)];
            if (pos.y >= y && pos.y < y + row.height) return i;
            y += row.height;
        }
        return -1;
    }

    std::vector<ReportRow> rows_;
    std::function<void(int)> on_file_;
    float width_ = 320.0f;
    float total_height_ = 24.0f;
    int hovered_ = -1;
};

std::string format_flags(const IncludeEdge& edge)
{
    std::string flags;
    if (edge.semantic_unused) flags += "[UNUSED] ";
    if (edge.status == EdgeStatus::Unresolved) flags += "[unresolved] ";
    if (edge.status == EdgeStatus::External) flags += "[external] ";
    if (edge.structural_candidate) flags += "[candidate] ";
    if (edge.conditional) flags += "[cond] ";
    return flags;
}

} // namespace

DepGraphDemo::DepGraphDemo(xel::ui::UIRoot& root, xel::ui::UISystem* uisys)
    : root_(&root), uisys_(uisys)
{
    auto header = std::make_unique<xel::ui::Hbox>(0.0f, 0.0f, 0.0f, 44.0f);
    header->set_padding(6.0f);
    header->set_spacing(6.0f);
    header->set_cross_align(xel::ui::Align::center_left());

    auto analyze = std::make_unique<xel::ui::Button>("Analyze", [this] { start_analysis(); });
    analyze_button_ = analyze.get();
    header->add(std::move(analyze));

    auto cancel = std::make_unique<xel::ui::Button>("Cancel", [this] {
        if (cancel_) cancel_->store(true);
    });
    cancel_button_ = cancel.get();
    cancel->set_enabled(false);
    header->add(std::move(cancel));

    auto run_unused = std::make_unique<xel::ui::Button>("Run unused", [this] {
        start_semantic_scan(false);
    });
    run_unused_button_ = run_unused.get();
    header->add(std::move(run_unused));

    auto run_selected = std::make_unique<xel::ui::Button>("Unused: Selected", [this] {
        start_semantic_scan(true);
    });
    run_selected_button_ = run_selected.get();
    header->add(std::move(run_selected));

    auto fit = std::make_unique<xel::ui::Button>("Fit", [this] {
        if (graph_) graph_->fit();
    });
    fit_button_ = fit.get();
    header->add(std::move(fit));

    header->add(std::make_unique<xel::ui::Label>("Search", 13.0f));
    auto search = std::make_unique<xel::ui::TextInput>("", 190.0f);
    search_input_ = search.get();
    search_input_->set_on_change([this](const std::string& text) {
        if (!graph_) return;
        graph_->set_context_dir(text.find('/') != std::string::npos ? text : std::string{});
        graph_->set_search(text);
        if (!text.empty()) graph_->focus_first_match();
    });
    header->add(std::move(search));

    auto header_push = std::make_unique<xel::ui::Spacer>(0.0f, 0.0f);
    header_push->set_flex_grow(1.0f);
    header->add(std::move(header_push));
    header->add(std::make_unique<xel::ui::Label>("dep_graph", 13.0f));

    // 左侧配置面板
    auto left = std::make_unique<xel::ui::ScrollPanel>(0.0f, 0.0f, 300.0f, 400.0f);
    left_panel_ = left.get();
    left->set_spacing(5.0f);
    left->set_cross_align(xel::ui::Align::top_left());

    auto left_label = [&](std::string text, float size = 12.0f) {
        auto label = std::make_unique<xel::ui::Label>(std::move(text), size);
        label->set_wrap(true);
        label->set_max_size({260.0f, 1.0e6f});
        left->add(std::move(label));
    };

    left_label("Excludes / Add（排除；! 开头=添加/反排除，一行一条）", 13.0f);
    auto exclude = std::make_unique<xel::ui::TextInput>(join_lines(default_excludes()), 255.0f);
    exclude_input_ = exclude.get();
    exclude_input_->set_multiline(true);
    exclude_input_->set_max_height(190.0f);
    left->add(std::move(exclude));
    auto reset = std::make_unique<xel::ui::Button>("Reset default excludes", [this] {
        reset_excludes();
    });
    left->add(std::move(reset));

    left_label("Layout", 13.0f);
    auto file_view = std::make_unique<xel::ui::Checkbox>("File view", false, [this](bool on) {
        if (!graph_) return;
        if (on) {
            if (file_layers_box_) file_layers_box_->set_checked(false);
            if (layer_box_) layer_box_->set_checked(false);
            if (focus_box_) focus_box_->set_checked(false);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Files);
        } else if (graph_->layout_mode() == GraphCanvas::LayoutMode::Files) {
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        }
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });
    file_view_box_ = file_view.get();
    left->add(std::move(file_view));
    auto file_layers = std::make_unique<xel::ui::Checkbox>("Dependency layers", false, [this](bool on) {
        if (!graph_) return;
        if (on) {
            if (file_view_box_) file_view_box_->set_checked(false);
            if (layer_box_) layer_box_->set_checked(false);
            if (focus_box_) focus_box_->set_checked(false);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::FileLayers);
        } else if (graph_->layout_mode() == GraphCanvas::LayoutMode::FileLayers) {
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        }
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });
    file_layers_box_ = file_layers.get();
    left->add(std::move(file_layers));
    auto layer_view = std::make_unique<xel::ui::Checkbox>("Layer view", false, [this](bool on) {
        if (!graph_) return;
        if (on) {
            if (file_view_box_) file_view_box_->set_checked(false);
            if (file_layers_box_) file_layers_box_->set_checked(false);
            if (focus_box_) focus_box_->set_checked(false);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Layers);
        } else if (graph_->layout_mode() == GraphCanvas::LayoutMode::Layers) {
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        }
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });
    layer_box_ = layer_view.get();
    left->add(std::move(layer_view));
    auto focus_view = std::make_unique<xel::ui::Checkbox>("Focus view", false, [this](bool on) {
        if (!graph_) return;
        if (on) {
            if (file_view_box_) file_view_box_->set_checked(false);
            if (file_layers_box_) file_layers_box_->set_checked(false);
            if (layer_box_) layer_box_->set_checked(false);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Focus);
        } else if (graph_->layout_mode() == GraphCanvas::LayoutMode::Focus) {
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        }
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });
    focus_box_ = focus_view.get();
    left->add(std::move(focus_view));
    auto focus_selected = std::make_unique<xel::ui::Button>("Focus selected", [this] {
        focus_selected_file();
    });
    focus_selected_button_ = focus_selected.get();
    left->add(std::move(focus_selected));
    auto fit_visible = std::make_unique<xel::ui::Button>("Fit visible", [this] {
        fit_visible_view();
    });
    fit_visible_button_ = fit_visible.get();
    left->add(std::move(fit_visible));
    auto reset_layout = std::make_unique<xel::ui::Button>("Reset layout", [this] {
        reset_layout_positions();
    });
    reset_layout_button_ = reset_layout.get();
    left->add(std::move(reset_layout));

    left_label("View options", 13.0f);
    auto all_edges = std::make_unique<xel::ui::Checkbox>("All edges", false, [this](bool on) {
        if (graph_) graph_->set_show_all_edges(on);
    });
    all_edges_box_ = all_edges.get();
    left->add(std::move(all_edges));
    auto aggregate = std::make_unique<xel::ui::Checkbox>("Aggregate edges", false, [this](bool on) {
        if (graph_) graph_->set_show_aggregate_edges(on);
    });
    aggregate_box_ = aggregate.get();
    left->add(std::move(aggregate));
    auto curved = std::make_unique<xel::ui::Checkbox>("Curved edges", false, [this](bool on) {
        if (graph_) graph_->set_curved_edges(on);
    });
    curved_box_ = curved.get();
    left->add(std::move(curved));
    auto arrows = std::make_unique<xel::ui::Checkbox>("Arrows", true, [this](bool on) {
        if (graph_) graph_->set_show_arrows(on);
    });
    arrows_box_ = arrows.get();
    left->add(std::move(arrows));
    auto labels = std::make_unique<xel::ui::Checkbox>("Labels", true, [this](bool on) {
        if (graph_) graph_->set_show_labels(on);
    });
    labels_box_ = labels.get();
    left->add(std::move(labels));
    auto dim = std::make_unique<xel::ui::Checkbox>("Dim unrelated", true, [this](bool on) {
        if (graph_) graph_->set_dim_unrelated(on);
    });
    dim_box_ = dim.get();
    left->add(std::move(dim));

    left_label("Build dir（compile_commands.json 所在目录）", 13.0f);
    auto build = std::make_unique<xel::ui::TextInput>("build", 255.0f);
    build_dir_input_ = build.get();
    left->add(std::move(build));

    left_label("clang-tidy path（留空自动检测）", 13.0f);
    const std::string detected = detect_clang_tidy();
    auto clang = std::make_unique<xel::ui::TextInput>(detected, 255.0f);
    clang_path_input_ = clang.get();
    left->add(std::move(clang));

    auto clang_status = std::make_unique<xel::ui::Label>(
        detected.empty() ? "clang-tidy: 未找到（可手动填写路径）" : ("clang-tidy: auto " + detected),
        12.0f);
    clang_status_label_ = clang_status.get();
    clang_status_label_->set_wrap(true);
    clang_status_label_->set_max_size({255.0f, 100.0f});
    left->add(std::move(clang_status));

    left_label("Summary", 13.0f);
    auto summary = std::make_unique<xel::ui::Label>("尚未扫描", 12.0f);
    summary_label_ = summary.get();
    summary_label_->set_wrap(true);
    summary_label_->set_max_size({260.0f, 1.0e6f});
    left->add(std::move(summary));

    left_label("提示：默认结构扫描不自动跑 clang-tidy；Run unused 分析全部源文件，Unused: Selected 只分析选中 .cpp。规则一行一条：普通行=排除，!pattern=添加/反排除（后命中生效）；规则变化后点 Analyze 生效。", 12.0f);

    // 中间图画布
    auto graph = std::make_unique<GraphCanvas>();
    graph_ = graph.get();
    graph_->set_on_select([this](int id) {
        selected_file_ = id;
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });
    graph_->set_on_edge_select([this](const GraphCanvas::EdgeSelection& sel) {
        selected_edge_ = {};
        selected_edge_.active = !sel.from_label.empty() || sel.from_file >= 0 || sel.to_file >= 0;
        selected_edge_.include_index = sel.include_index;
        selected_edge_.from_file = sel.from_file;
        selected_edge_.to_file = sel.to_file;
        selected_edge_.count = sel.count;
        selected_edge_.unused = sel.unused;
        selected_edge_.from_label = sel.from_label;
        selected_edge_.to_label = sel.to_label;
        details_dirty_ = true;
    });
    graph_->set_on_cluster_selected([this](const std::string& key) {
        set_selected_cluster(key);
    });
    graph_->set_on_breadcrumb_activate([this](const std::string& path) {
        navigate_path(path);
    });
    graph_->set_on_cluster_activate([this](const std::string& key) {
        const std::string cluster = key;
        if (file_view_box_) file_view_box_->set_checked(true);
        if (file_layers_box_) file_layers_box_->set_checked(false);
        if (layer_box_) layer_box_->set_checked(false);
        if (focus_box_) focus_box_->set_checked(false);
        if (graph_) graph_->set_layout_mode(GraphCanvas::LayoutMode::Files);
        if (search_input_) search_input_->set_text(cluster, false);
        if (graph_) {
            graph_->set_context_dir(cluster);
            graph_->set_search(cluster);
        }
        selected_file_ = -1;
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
    });

    auto right = std::make_unique<xel::ui::ScrollPanel>(0.0f, 0.0f, 380.0f, 400.0f);
    right_panel_ = right.get();
    right->set_spacing(5.0f);
    right->set_cross_align(xel::ui::Align::top_left());

    auto footer = std::make_unique<xel::ui::Label>("ready", 12.0f);
    footer_label_ = footer.get();
    footer_label_->set_pixel_snap(true);

    auto layout = std::make_unique<DepShellLayout>(
        std::move(header), std::move(left), std::move(graph), std::move(right), std::move(footer));
    layout->set_preferred_size({1360.0f, 860.0f});
    root_->add(std::move(layout));

    if (uisys_ != nullptr) {
        uisys_->set_global_key_handler([this](const xel::event::InputEvent& event) {
            if (event.type != xel::event::InputEvent::Type::KeyDown) return false;
            const bool ctrl = xel::event::has_modifier(event.mods, xel::event::Modifier::Control);
            if (ctrl && event.key == xel::event::KeyCode::F) {
                if (search_input_ && uisys_) uisys_->set_focus(search_input_);
                return true;
            }
            if (uisys_ && uisys_->focused() == search_input_) {
                if (event.key == xel::event::KeyCode::Enter
                    || event.key == xel::event::KeyCode::KeypadEnter) {
                    const bool forward = !xel::event::has_modifier(event.mods,
                                                                    xel::event::Modifier::Shift);
                    if (graph_) graph_->focus_next_match(forward);
                    return true;
                }
                if (event.key == xel::event::KeyCode::Escape
                    && event.mods == xel::event::Modifier::None) {
                    if (search_input_) search_input_->set_text("", false);
                    if (graph_) {
                        graph_->set_context_dir("");
                        graph_->set_search("");
                    }
                    uisys_->set_focus(graph_);
                    return true;
                }
            }
            return false;
        });
    }

    details_dirty_ = true;
    start_analysis();
}

DepGraphDemo::~DepGraphDemo()
{
    if (uisys_ != nullptr) uisys_->set_global_key_handler({});
    if (cancel_) cancel_->store(true);
    if (worker_.joinable()) worker_.join();
}

std::vector<std::string> DepGraphDemo::active_excludes() const
{
    std::vector<std::string> patterns;
    if (exclude_input_ == nullptr) return patterns;
    for (const std::string& line : split_lines(exclude_input_->text())) {
        const std::string trimmed = trim_copy(line);
        if (!trimmed.empty()) patterns.push_back(trimmed);
    }
    return patterns;
}

void DepGraphDemo::reset_excludes()
{
    if (exclude_input_ == nullptr) return;
    exclude_input_->set_text(join_lines(default_excludes()));
}

void DepGraphDemo::start_analysis()
{
    if (state_) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->running) return;
    }
    if (worker_.joinable()) worker_.join();

    AnalysisOptions options;
    options.root = default_project_root();
    const std::string build_text = build_dir_input_ ? trim_copy(build_dir_input_->text()) : "build";
    options.build_dir = build_text.empty() ? fs::path("build") : fs::path(build_text);
    options.excludes = active_excludes();

    cancel_ = std::make_shared<std::atomic_bool>(false);
    auto state = std::make_shared<WorkerState>();
    state_ = state;
    last_revision_ = -1;
    semantic_done_ = false;
    details_dirty_ = true;
    if (footer_label_) footer_label_->set_text("开始结构扫描...");
    update_buttons();

    worker_ = std::thread([state, options]() {
        const auto set_status = [&](const std::string& text) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->status = text;
        };
        set_status("收集源文件...");
        AnalysisResult result = analyze(options, set_status);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->result = std::make_shared<AnalysisResult>(std::move(result));
            state->structural_ready = true;
            state->status = "结构分析完成";
            state->revision++;
            state->running = false;
            state->finished = true;
            state->revision++;
        }
    });
}

void DepGraphDemo::start_semantic_scan(bool selected_only)
{
    if (current_result_ == nullptr) {
        if (footer_label_) footer_label_->set_text("请先 Analyze 生成依赖图");
        return;
    }
    if (state_) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (state_->running) return;
    }
    if (worker_.joinable()) worker_.join();

    auto base_result = current_result_;
    std::vector<std::string> sources;
    if (selected_only) {
        if (!selected_is_source()) {
            if (footer_label_) footer_label_->set_text("请选中一个源文件后再点 Unused: Selected");
            return;
        }
        sources.push_back(base_result->nodes[static_cast<std::size_t>(selected_file_)].rel_path);
    } else {
        for (const FileNode& node : base_result->nodes) {
            if (node.kind == NodeKind::Source) sources.push_back(node.rel_path);
        }
    }
    if (sources.empty()) {
        if (footer_label_) footer_label_->set_text("当前扫描结果中没有可分析的源文件");
        return;
    }

    AnalysisOptions options;
    options.root = default_project_root();
    const std::string build_text = build_dir_input_ ? trim_copy(build_dir_input_->text()) : "build";
    options.build_dir = build_text.empty() ? fs::path("build") : fs::path(build_text);
    std::string tool = clang_path_input_ ? trim_copy(clang_path_input_->text()) : std::string{};
    if (tool.empty()) tool = detect_clang_tidy();
    int jobs = 2;
    if (const char* env = std::getenv("COSINE_DEP_GRAPH_JOBS")) {
        jobs = std::clamp(std::atoi(env), 1, 4);
    }
    auto cache_snapshot = semantic_cache_;
    cancel_ = std::make_shared<std::atomic_bool>(false);
    auto state = std::make_shared<WorkerState>();
    state_ = state;
    state->semantic_only = true;
    semantic_done_ = false;
    last_semantic_cache_hits_ = 0;
    state->total = static_cast<int>(sources.size());
    state->status = selected_only ? "unused: 分析选中文件..." : "unused: 准备缓存...";
    state->running = true;
    last_revision_ = -1;
    update_buttons();

    worker_ = std::thread([
        state, cancel = cancel_, options, base_result, sources, tool, jobs,
        cache_snapshot = std::move(cache_snapshot), selected_only]() {
        auto set_status = [&](const std::string& text) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->status = text;
        };

        // 计算每个文件的内容签名 以及每个 TU 的传递头文件签名
        std::error_code ec;
        uint64_t common = 1469598103934665603ull;
        hash_mix(common, static_cast<uint64_t>(std::hash<std::string>{}(tool)));
        const fs::path build_dir = options.build_dir.is_absolute()
            ? options.build_dir : options.root / options.build_dir;
        const fs::path compile_db = build_dir / "compile_commands.json";
        hash_mix(common, file_signature(compile_db));
        if (!tool.empty()) hash_mix(common, file_signature(fs::path(tool)));

        std::vector<uint64_t> node_stamps(base_result->nodes.size(), 0);
        for (const FileNode& node : base_result->nodes) {
            node_stamps[static_cast<std::size_t>(node.id)] = file_signature(fs::path(node.abs_path));
        }
        std::unordered_map<std::string, int> rel_to_id;
        for (const FileNode& node : base_result->nodes) rel_to_id[node.rel_path] = node.id;
        const auto adjacency = build_adjacency(*base_result);

        struct Pending
        {
            std::string rel;
            uint64_t stamp = 0;
        };
        std::vector<Pending> misses;
        std::vector<SemanticUnusedHit> cached_hits;
        int cache_hits = 0;
        std::vector<unsigned char> visited(base_result->nodes.size(), 0);
        std::vector<int> stack;
        for (const std::string& rel : sources) {
            const auto found = rel_to_id.find(rel);
            if (found == rel_to_id.end()) continue;
            const int source_id = found->second;
            std::fill(visited.begin(), visited.end(), 0);
            stack.clear();
            uint64_t stamp = common;
            hash_mix(stamp, node_stamps[static_cast<std::size_t>(source_id)]);
            visited[static_cast<std::size_t>(source_id)] = 1;
            stack.push_back(source_id);
            while (!stack.empty()) {
                const int current = stack.back();
                stack.pop_back();
                for (const int next : adjacency[static_cast<std::size_t>(current)]) {
                    if (next < 0 || next >= static_cast<int>(visited.size())
                        || visited[static_cast<std::size_t>(next)]) {
                        continue;
                    }
                    visited[static_cast<std::size_t>(next)] = 1;
                    hash_mix(stamp, node_stamps[static_cast<std::size_t>(next)]);
                    stack.push_back(next);
                }
            }
            const auto cache_it = cache_snapshot.find(rel);
            if (cache_it != cache_snapshot.end() && cache_it->second.stamp == stamp) {
                ++cache_hits;
                for (const SemanticUnusedHit& hit : cache_it->second.hits) cached_hits.push_back(hit);
            } else {
                misses.push_back({rel, stamp});
            }
        }

        auto updated = std::make_shared<AnalysisResult>(*base_result);
        if (!cached_hits.empty()) apply_semantic_hits(*updated, cached_hits);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->result = updated;
            state->cache_hits = cache_hits;
            state->cache_misses = static_cast<int>(misses.size());
            state->processed = 0;
            state->total = static_cast<int>(misses.size());
            state->status = std::format("unused: 缓存命中 {} · 待分析 {}", cache_hits, misses.size());
            state->revision++;
        }

        if (misses.empty()) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->semantic_attempted = true;
            state->semantic_ok = true;
            state->clang_tool = tool;
            state->status = std::format("分析完成 · unused {} · 缓存命中 {}/{}",
                                        state->result ? state->result->unused_hits.size() : 0,
                                        cache_hits, cache_hits);
            state->revision++;
            state->running = false;
            state->finished = true;
            state->revision++;
            return;
        }

        ClangOptions clang;
        clang.root = options.root;
        clang.build_dir = options.build_dir;
        clang.clang_tidy_path = tool;
        clang.cancel = cancel;
        clang.jobs = jobs;
        for (const Pending& p : misses) clang.source_files.push_back(p.rel);
        const int total_cache = cache_hits + static_cast<int>(misses.size());
        clang.progress = [state, cache_hits, total_cache](
                             int done, int total, const std::string& label) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->processed = done;
            state->total = total;
            state->status = std::format("unused {}/{}  {}  · 缓存命中 {}/{}",
                                        done, total, label, cache_hits, total_cache);
        };
        ClangResult clang_result = run_clang_tidy(clang);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            auto next = std::make_shared<AnalysisResult>(*state->result);
            apply_semantic_hits(*next, clang_result.hits);
            state->result = next;
            state->clang_tool = clang_result.tool_path.empty() ? tool : clang_result.tool_path;
            state->clang_error = clang_result.error;
            state->warnings = clang_result.warnings;
            state->semantic_attempted = true;
            state->semantic_ok = clang_result.ok;
            state->semantic_cancelled = clang_result.cancelled;
            state->processed = clang_result.processed;
            state->total = static_cast<int>(misses.size());
            std::unordered_map<std::string, uint64_t> stamp_by_source;
            for (const Pending& p : misses) stamp_by_source[p.rel] = p.stamp;
            for (const ClangSourceResult& sr : clang_result.source_results) {
                if (!sr.cacheable) continue;
                const auto it = stamp_by_source.find(sr.source_rel);
                if (it == stamp_by_source.end()) continue;
                CacheUpdate update;
                update.source_rel = sr.source_rel;
                update.stamp = it->second;
                update.hits = sr.hits;
                state->cache_updates.push_back(std::move(update));
            }
            const std::size_t unused_count = next->unused_hits.size();
            const int total_cache = cache_hits + static_cast<int>(misses.size());
            if (clang_result.cancelled) {
                state->status = std::format("unused 已取消 · 缓存命中 {}/{}", cache_hits, total_cache);
            } else if (!clang_result.error.empty()) {
                state->status = "unused 失败: " + clang_result.error;
            } else {
                state->status = std::format("分析完成 · unused {} · 缓存命中 {}/{}",
                                            unused_count, cache_hits, total_cache);
            }
            state->revision++;
            state->running = false;
            state->finished = true;
            state->revision++;
        }
    });
}

bool DepGraphDemo::selected_is_source() const
{
    if (current_result_ == nullptr || selected_file_ < 0
        || selected_file_ >= static_cast<int>(current_result_->nodes.size())) {
        return false;
    }
    return current_result_->nodes[static_cast<std::size_t>(selected_file_)].kind == NodeKind::Source;
}

void DepGraphDemo::update_buttons()
{
    bool running = false;
    if (state_) {
        std::lock_guard<std::mutex> lock(state_->mutex);
        running = state_->running;
    }
    const bool cancel_requested = cancel_ && cancel_->load();
    if (analyze_button_) analyze_button_->set_enabled(!running);
    if (cancel_button_) cancel_button_->set_enabled(running && !cancel_requested);
    if (run_unused_button_) run_unused_button_->set_enabled(!running && current_result_ != nullptr);
    if (run_selected_button_) run_selected_button_->set_enabled(!running && selected_is_source());
    if (focus_selected_button_) {
        focus_selected_button_->set_enabled(current_result_ != nullptr && selected_file_ >= 0);
    }
    if (fit_visible_button_) fit_visible_button_->set_enabled(current_result_ != nullptr);
    if (reset_layout_button_) reset_layout_button_->set_enabled(current_result_ != nullptr);
    worker_was_running_ = running;
}

void DepGraphDemo::update_clang_status(const std::string& error, const std::string& tool,
                                       bool attempted, bool ok, bool cancelled)
{
    if (!clang_status_label_) return;
    std::string text;
    if (!error.empty()) {
        text = "clang-tidy: " + error;
    } else if (attempted) {
        text = "clang-tidy: " + (tool.empty() ? std::string("未找到") : tool);
        if (cancelled) text += " · 已取消";
        else if (ok) text += std::format(" · unused {}",
            current_result_ ? current_result_->unused_hits.size() : 0);
    } else {
        const std::string path = clang_path_input_ ? trim_copy(clang_path_input_->text()) : "";
        text = path.empty() ? "clang-tidy: 未找到（可手动填写路径）" : "clang-tidy: " + path;
    }
    if (text != last_clang_text_) {
        last_clang_text_ = text;
        clang_status_label_->set_text(text);
    }
}

void DepGraphDemo::poll_worker()
{
    if (!state_) return;
    int revision = 0;
    bool running = false;
    bool finished = false;
    bool semantic_only = false;
    bool semantic_attempted = false;
    bool semantic_ok = false;
    bool semantic_cancelled = false;
    std::string status;
    std::string clang_error;
    std::string clang_tool;
    int processed = 0;
    int total = 0;
    int cache_hits = 0;
    int cache_misses = 0;
    bool structural_ready = false;
    std::shared_ptr<AnalysisResult> result;
    std::vector<CacheUpdate> cache_updates;
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        revision = state_->revision;
        running = state_->running;
        finished = state_->finished;
        semantic_only = state_->semantic_only;
        semantic_attempted = state_->semantic_attempted;
        semantic_ok = state_->semantic_ok;
        semantic_cancelled = state_->semantic_cancelled;
        status = state_->status;
        clang_error = state_->clang_error;
        clang_tool = state_->clang_tool;
        processed = state_->processed;
        total = state_->total;
        cache_hits = state_->cache_hits;
        cache_misses = state_->cache_misses;
        structural_ready = state_->structural_ready;
        result = state_->result;
        cache_updates = std::move(state_->cache_updates);
        state_->cache_updates.clear();
    }

    (void)structural_ready;
    if (cache_hits > 0 || cache_misses > 0) last_semantic_cache_hits_ = cache_hits;
    for (CacheUpdate& update : cache_updates) {
        SemanticCacheEntry entry;
        entry.stamp = update.stamp;
        entry.hits = std::move(update.hits);
        semantic_cache_[update.source_rel] = std::move(entry);
    }

    if (revision != last_revision_) {
        last_revision_ = revision;
        if (result) {
            const bool had_result = current_result_ != nullptr;
            current_result_ = result;
            if (graph_ && graph_result_ != current_result_.get()) {
                graph_result_ = current_result_.get();
                graph_->set_result(current_result_.get(), had_result && semantic_only);
            } else if (graph_) {
                graph_->refresh_result();
            }
            update_summary();
            details_dirty_ = true;
        }
    }

    if (footer_label_) {
        std::string footer = status;
        if (total > 0 && running) {
            footer += std::format("  ·  {}/{}", processed, total);
        }
        if (cache_hits > 0 || cache_misses > 0) {
            footer += std::format("  · cache hit {}/{}", cache_hits, cache_hits + cache_misses);
        }
        if (footer != last_footer_) {
            last_footer_ = footer;
            footer_label_->set_text(footer);
        }
    }
    update_clang_status(clang_error, clang_tool, semantic_attempted, semantic_ok,
                        semantic_cancelled);
    update_buttons();

    if (finished && semantic_attempted) semantic_done_ = true;
    if (finished && worker_.joinable()) worker_.join();
}

bool DepGraphDemo::select_file_by_path(const std::string& rel_path)
{
    if (!current_result_) return false;
    for (const FileNode& node : current_result_->nodes) {
        if (node.rel_path == rel_path) {
            select_file(node.id, true);
            return true;
        }
    }
    return false;
}

void DepGraphDemo::set_aggregate_edges(bool on)
{
    if (aggregate_box_) aggregate_box_->set_checked(on);
    if (graph_) graph_->set_show_aggregate_edges(on);
    selected_edge_ = {};
    details_dirty_ = true;
}

void DepGraphDemo::set_curved_edges(bool on)
{
    if (curved_box_) curved_box_->set_checked(on);
    if (graph_) graph_->set_curved_edges(on);
}

void DepGraphDemo::show_layer_view()
{
    if (!graph_) return;
    if (file_view_box_) file_view_box_->set_checked(false);
    if (file_layers_box_) file_layers_box_->set_checked(false);
    if (focus_box_) focus_box_->set_checked(false);
    if (layer_box_) layer_box_->set_checked(true);
    graph_->set_layout_mode(GraphCanvas::LayoutMode::Layers);
    selected_cluster_.clear();
    selected_edge_ = {};
    details_dirty_ = true;
    update_buttons();
}

void DepGraphDemo::show_file_layers_view()
{
    if (!graph_) return;
    if (file_view_box_) file_view_box_->set_checked(false);
    if (file_layers_box_) file_layers_box_->set_checked(true);
    if (layer_box_) layer_box_->set_checked(false);
    if (focus_box_) focus_box_->set_checked(false);
    graph_->set_layout_mode(GraphCanvas::LayoutMode::FileLayers);
    selected_cluster_.clear();
    selected_edge_ = {};
    details_dirty_ = true;
    update_buttons();
}

void DepGraphDemo::navigate_path(const std::string& path)
{
    if (!graph_) return;
    if (path.empty()) {
        if (file_view_box_) file_view_box_->set_checked(false);
        if (file_layers_box_) file_layers_box_->set_checked(false);
        if (layer_box_) layer_box_->set_checked(false);
        if (focus_box_) focus_box_->set_checked(false);
        if (search_input_) search_input_->set_text("", false);
        graph_->set_context_dir("");
        graph_->set_search("");
        graph_->set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        selected_file_ = -1;
        selected_cluster_.clear();
        selected_edge_ = {};
        details_dirty_ = true;
        update_buttons();
        return;
    }
    int file_id = -1;
    if (current_result_) {
        for (const FileNode& node : current_result_->nodes) {
            if (node.rel_path == path) {
                file_id = node.id;
                break;
            }
        }
    }
    if (file_id >= 0) {
        select_file(file_id, true);
        return;
    }
    const bool keep_file_layers = graph_->layout_mode() == GraphCanvas::LayoutMode::FileLayers;
    if (file_view_box_) file_view_box_->set_checked(!keep_file_layers);
    if (file_layers_box_) file_layers_box_->set_checked(keep_file_layers);
    if (layer_box_) layer_box_->set_checked(false);
    if (focus_box_) focus_box_->set_checked(false);
    if (!keep_file_layers && graph_->layout_mode() != GraphCanvas::LayoutMode::Files) {
        graph_->set_layout_mode(GraphCanvas::LayoutMode::Files);
    }
    graph_->set_context_dir(path);
    graph_->set_selected_file(-1);
    graph_->set_search(path);
    if (search_input_) search_input_->set_text(path, false);
    selected_file_ = -1;
    selected_cluster_.clear();
    selected_edge_ = {};
    details_dirty_ = true;
    update_buttons();
}

bool DepGraphDemo::set_cluster_collapsed(const std::string& key, bool collapsed)
{
    if (!graph_) return false;
    if (graph_->layout_mode() != GraphCanvas::LayoutMode::Files) {
        if (file_view_box_) file_view_box_->set_checked(true);
        if (file_layers_box_) file_layers_box_->set_checked(false);
        if (layer_box_) layer_box_->set_checked(false);
        if (focus_box_) focus_box_->set_checked(false);
        graph_->set_layout_mode(GraphCanvas::LayoutMode::Files);
    }
    graph_->set_cluster_collapsed(key, collapsed);
    selected_edge_ = {};
    details_dirty_ = true;
    return graph_->cluster_collapsed(key) == collapsed;
}

bool DepGraphDemo::cluster_collapsed(const std::string& key) const
{
    return graph_ != nullptr && graph_->cluster_collapsed(key);
}

bool DepGraphDemo::focus_file_by_path(const std::string& rel_path)
{
    if (!current_result_) return false;
    for (const FileNode& node : current_result_->nodes) {
        if (node.rel_path != rel_path) continue;
        if (file_view_box_) file_view_box_->set_checked(false);
        if (file_layers_box_) file_layers_box_->set_checked(false);
        if (layer_box_) layer_box_->set_checked(false);
        if (focus_box_) focus_box_->set_checked(true);
        selected_file_ = node.id;
        selected_cluster_.clear();
        selected_edge_ = {};
        if (graph_) {
            graph_->set_selected_file(node.id);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Focus);
        }
        details_dirty_ = true;
        update_buttons();
        return true;
    }
    return false;
}

void DepGraphDemo::focus_selected_file()
{
    if (!graph_ || !current_result_ || selected_file_ < 0
        || selected_file_ >= static_cast<int>(current_result_->nodes.size())) {
        return;
    }
    if (file_view_box_) file_view_box_->set_checked(false);
    if (file_layers_box_) file_layers_box_->set_checked(false);
    if (layer_box_) layer_box_->set_checked(false);
    if (focus_box_) focus_box_->set_checked(true);
    selected_cluster_.clear();
    selected_edge_ = {};
    if (graph_->layout_mode() != GraphCanvas::LayoutMode::Focus) {
        graph_->set_layout_mode(GraphCanvas::LayoutMode::Focus);
    }
    graph_->set_selected_file(selected_file_);
    details_dirty_ = true;
    update_buttons();
}

void DepGraphDemo::fit_visible_view()
{
    if (graph_) graph_->fit_visible();
}

void DepGraphDemo::reset_layout_positions()
{
    if (graph_) graph_->clear_pinned_positions();
}

bool DepGraphDemo::focus_next_search_match(bool forward)
{
    return graph_ != nullptr && graph_->focus_next_match(forward);
}

bool DepGraphDemo::select_edge_by_include_index(int include_index)
{
    if (!graph_ || !current_result_ || include_index < 0
        || include_index >= static_cast<int>(current_result_->edges.size())) {
        return false;
    }
    const bool ok = graph_->select_include_edge(include_index);
    if (ok) details_dirty_ = true;
    return ok;
}

void DepGraphDemo::update_summary()
{
    if (!summary_label_) return;
    if (!current_result_) {
        summary_label_->set_text("尚未扫描");
        return;
    }
    const AnalysisResult& r = *current_result_;
    std::string text = std::format(
        "files {}  (headers {} / sources {})\n"
        "edges: project {}  external {}  unresolved {}\n"
        "conditional {}\n"
        "cycles {}  orphan headers {}\n"
        "structural candidates {}\n"
        "semantic unused {}",
        r.stats.files, r.stats.headers, r.stats.sources,
        r.stats.project_edges, r.stats.external_edges, r.stats.unresolved,
        r.stats.conditional, r.stats.cycles, r.stats.orphan_headers,
        r.stats.structural_candidates, r.stats.unused_hits);
    if (!r.cycles.empty()) {
        text += "\ncycles:";
        for (std::size_t i = 0; i < std::min<std::size_t>(r.cycles.size(), 5); ++i) {
            text += "\n  ";
            for (std::size_t k = 0; k < std::min<std::size_t>(r.cycles[i].size(), 3); ++k) {
                if (k != 0) text += " -> ";
                const int id = r.cycles[i][k];
                if (id >= 0 && id < static_cast<int>(r.nodes.size())) {
                    text += r.nodes[static_cast<std::size_t>(id)].rel_path;
                }
            }
            if (r.cycles[i].size() > 3) text += " ...";
        }
        if (r.cycles.size() > 5) text += std::format("\n  ... +{}", r.cycles.size() - 5);
    }
    summary_label_->set_text(std::move(text));
}

void DepGraphDemo::select_file(int file_id, bool focus)
{
    selected_file_ = file_id;
    selected_cluster_.clear();
    selected_edge_ = {};
    if (graph_) {
        const bool focus_mode = graph_->layout_mode() == GraphCanvas::LayoutMode::Focus;
        if (focus && !focus_mode && (graph_->layout_mode() == GraphCanvas::LayoutMode::Clusters
                                     || graph_->layout_mode() == GraphCanvas::LayoutMode::Layers)) {
            if (file_view_box_) file_view_box_->set_checked(true);
            if (file_layers_box_) file_layers_box_->set_checked(false);
            if (layer_box_) layer_box_->set_checked(false);
            if (focus_box_) focus_box_->set_checked(false);
            graph_->set_layout_mode(GraphCanvas::LayoutMode::Files);
        }
        graph_->set_selected_file(file_id);
        if (focus && file_id >= 0 && !focus_mode) graph_->focus_file(file_id);
    }
    details_dirty_ = true;
    update_buttons();
}

void DepGraphDemo::set_selected_cluster(const std::string& key)
{
    selected_file_ = -1;
    selected_cluster_ = key;
    selected_edge_ = {};
    if (graph_) {
        graph_->clear_edge_selection();
        graph_->set_selected_file(-1);
    }
    details_dirty_ = true;
    update_buttons();
}

void DepGraphDemo::rebuild_details()
{
    if (!right_panel_) return;
    xel::ui::Vbox* content = right_panel_->content();
    if (!content) return;
    content->clear_children();
    content->set_spacing(4.0f);

    std::vector<ReportRow> rows;
    auto title = [&](std::string text, float height = 28.0f) {
        rows.push_back({ReportRow::Kind::Title, std::move(text), -1, height});
    };
    auto text = [&](std::string value) {
        rows.push_back({ReportRow::Kind::Text, std::move(value), -1, 22.0f});
    };
    auto muted = [&](std::string value) {
        rows.push_back({ReportRow::Kind::Muted, std::move(value), -1, 22.0f});
    };
    auto link = [&](std::string value, int file_id, bool warning = false) {
        rows.push_back({warning ? ReportRow::Kind::Warning : ReportRow::Kind::Link,
                        std::move(value), file_id, 24.0f});
    };
    auto warning = [&](std::string value) {
        rows.push_back({ReportRow::Kind::Warning, std::move(value), -1, 22.0f});
    };

    const AnalysisResult* r = current_result_.get();
    if (r == nullptr) {
        title("Dependency Graph");
        text("点击 Analyze 生成依赖图。");
    } else if (selected_edge_.active) {
        title("Edge", 24.0f);
        const std::string from = selected_edge_.from_label.empty() ? "(unknown)"
                                                                   : selected_edge_.from_label;
        const std::string to = selected_edge_.to_label.empty() ? "(unknown)"
                                                               : selected_edge_.to_label;
        if (selected_edge_.from_file >= 0) {
            link("from: " + truncate_label(from, 48), selected_edge_.from_file);
        } else {
            text("from: " + truncate_label(from, 54));
        }
        if (selected_edge_.to_file >= 0) {
            link("to: " + truncate_label(to, 50), selected_edge_.to_file);
        } else {
            text("to: " + truncate_label(to, 56));
        }
        if (selected_edge_.include_index >= 0
            && selected_edge_.include_index < static_cast<int>(r->edges.size())) {
            const IncludeEdge& e = r->edges[static_cast<std::size_t>(selected_edge_.include_index)];
            const std::string include_line = std::format("L{}  #include {}{}{}", e.line,
                e.quoted ? "\"" : "<", e.raw, e.quoted ? "\"" : ">");
            text(truncate_label(include_line, 60));
            const std::string flags = format_flags(e);
            if (!flags.empty()) {
                const bool warn = e.semantic_unused || e.status == EdgeStatus::Unresolved;
                if (warn) warning(truncate_label(flags, 56));
                else muted(truncate_label(flags, 56));
            }
            muted(std::format("line {}  conditional {}  unused {}  candidate {}",
                              e.line, e.conditional ? "yes" : "no",
                              e.semantic_unused ? "yes" : "no",
                              e.structural_candidate ? "yes" : "no"));
            muted(std::format("status {}", e.status == EdgeStatus::Project ? "project"
                                  : (e.status == EdgeStatus::External ? "external" : "unresolved")));
        } else {
            text(std::format("aggregate edge  includes {}  unused {}",
                             selected_edge_.count, selected_edge_.unused));
            muted("关闭 Aggregate edges 可查看单条 include");
        }
        title("提示", 22.0f);
        muted("点击上方 from/to 链接跳转文件；点击其他边切换详情；Esc 取消选择。");
    } else if (selected_file_ >= 0 && selected_file_ < static_cast<int>(r->nodes.size())) {
        const FileNode& node = r->nodes[static_cast<std::size_t>(selected_file_)];
        title("File: " + truncate_label(node.rel_path, 46));
        muted(std::format("{}  ·  dir {}", node.kind == NodeKind::Header ? "header" : "source",
                          node.directory));
        text(std::format("in {}  out {}  cycle {}  unused {}", node.incoming, node.outgoing,
                         node.in_cycle ? "yes" : "no", node.semantic_unused));
        if (node.in_cycle) warning("cycle membership: yes");

        std::vector<const IncludeEdge*> direct;
        std::vector<const IncludeEdge*> incoming;
        for (const IncludeEdge& edge : r->edges) {
            if (edge.from == selected_file_) direct.push_back(&edge);
            if (edge.to == selected_file_) incoming.push_back(&edge);
        }

        title(std::format("Direct includes ({})", direct.size()), 24.0f);
        const int max_direct = 80;
        for (int i = 0; i < static_cast<int>(direct.size()) && i < max_direct; ++i) {
            const IncludeEdge& e = *direct[static_cast<std::size_t>(i)];
            const std::string target = e.to >= 0 && e.to < static_cast<int>(r->nodes.size())
                ? r->nodes[static_cast<std::size_t>(e.to)].rel_path
                : (e.status == EdgeStatus::External ? ("external:" + e.raw) : e.raw);
            const std::string label = truncate_label(
                std::format("L{} {}{}", e.line, format_flags(e), target), 58);
            const bool warn = e.semantic_unused || e.status == EdgeStatus::Unresolved;
            if (e.to >= 0) link(label, e.to, warn);
            else if (warn) warning(label);
            else muted(label);
        }
        if (static_cast<int>(direct.size()) > max_direct) {
            muted(std::format("... +{} more", static_cast<int>(direct.size()) - max_direct));
        }

        title(std::format("Included by ({})", incoming.size()), 24.0f);
        const int max_incoming = 60;
        for (int i = 0; i < static_cast<int>(incoming.size()) && i < max_incoming; ++i) {
            const IncludeEdge& e = *incoming[static_cast<std::size_t>(i)];
            if (e.from < 0 || e.from >= static_cast<int>(r->nodes.size())) continue;
            const int from_id = e.from;
            link(truncate_label(std::format("L{} {}", e.line,
                r->nodes[static_cast<std::size_t>(from_id)].rel_path), 58), from_id);
        }
        if (static_cast<int>(incoming.size()) > max_incoming) {
            muted(std::format("... +{} more", static_cast<int>(incoming.size()) - max_incoming));
        }
    } else if (!selected_cluster_.empty()) {
        title("Cluster: " + truncate_label(selected_cluster_, 44));
        int count = 0;
        int unused = 0;
        for (const FileNode& node : r->nodes) {
            if (node.rel_path.rfind(selected_cluster_ + "/", 0) != 0
                && node.rel_path != selected_cluster_) {
                continue;
            }
            ++count;
            unused += node.semantic_unused;
        }
        text(std::format("files {}  semantic unused {}", count, unused));
        int shown = 0;
        for (const FileNode& node : r->nodes) {
            if (node.rel_path.rfind(selected_cluster_ + "/", 0) != 0
                && node.rel_path != selected_cluster_) {
                continue;
            }
            if (shown >= 120) break;
            const int id = node.id;
            std::string label = node.rel_path;
            if (node.semantic_unused > 0) label += std::format("  [unused {}]", node.semantic_unused);
            if (node.in_cycle) label += "  [cycle]";
            link(truncate_label(label, 58), id, node.in_cycle || node.semantic_unused > 0);
            ++shown;
        }
        if (count > shown) muted(std::format("... +{} more", count - shown));
    } else {
        title(std::format("Unused includes (clang-tidy): {}", r->unused_hits.size()));
        if (r->unused_hits.empty()) {
            muted("无语义 unused 报告。");
            muted("clang-tidy 默认不自动运行；点 Run unused 或选中源文件后点 Unused: Selected。");
        } else {
            std::unordered_map<std::string, int> id_by_rel;
            for (const FileNode& node : r->nodes) id_by_rel[node.rel_path] = node.id;
            int shown = 0;
            for (const SemanticUnusedHit& hit : r->unused_hits) {
                if (shown >= 120) break;
                const auto it = id_by_rel.find(hit.rel_path);
                const std::string label = truncate_label(
                    std::format("L{} {}  {}", hit.line, hit.rel_path, hit.raw), 58);
                if (it != id_by_rel.end()) link(label, it->second, true);
                else warning(label);
                ++shown;
            }
            if (static_cast<int>(r->unused_hits.size()) > shown) {
                muted(std::format("... +{} more", static_cast<int>(r->unused_hits.size()) - shown));
            }
        }

        title(std::format("Structural candidates: {}", r->stats.structural_candidates));
        if (r->stats.structural_candidates == 0) {
            muted("没有结构性冗余候选。");
        } else {
            int shown = 0;
            for (const IncludeEdge& edge : r->edges) {
                if (!edge.structural_candidate) continue;
                if (shown >= 80) break;
                if (edge.from < 0 || edge.from >= static_cast<int>(r->nodes.size())) continue;
                const FileNode& from = r->nodes[static_cast<std::size_t>(edge.from)];
                const std::string label = truncate_label(
                    std::format("L{} {} -> {}", edge.line, from.rel_path, edge.raw), 58);
                link(label, edge.from);
                ++shown;
            }
            if (r->stats.structural_candidates > shown) {
                muted(std::format("... +{} more", r->stats.structural_candidates - shown));
            }
        }
    }

    auto view = std::make_unique<ReportView>();
    view->set_width(std::clamp(right_panel_->width() - 32.0f, 220.0f, 380.0f));
    view->set_rows(std::move(rows), [this](int id) { select_file(id, true); });
    content->add(std::move(view));
    right_panel_->invalidate_measure();
    right_panel_->mark_layout_dirty();
}

void DepGraphDemo::update(float dt)
{
    (void)dt;
    poll_worker();
    if (details_dirty_) {
        details_dirty_ = false;
        rebuild_details();
    }
}
} // namespace dep_graph
