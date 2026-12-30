#include "graph_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <queue>
#include <utility>

namespace dep_graph
{
namespace graphics = xel::graphics;
namespace ui = xel::ui;

namespace
{
// 大图自动降级阈值：超过后简化曲线采样、关闭箭头/计数，极密集时只保留相关边
constexpr int kDenseEdgeThreshold = 2000;
constexpr int kVeryDenseEdgeThreshold = 3500;
constexpr int kHardDenseEdgeThreshold = 5000;

std::string lower_copy(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string basename_of(const std::string& path)
{
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

glm::vec4 with_alpha(glm::vec4 color, float alpha)
{
    color.a = alpha;
    return color;
}

glm::vec2 rect_center(const xel::ui::Rect& rect)
{
    return rect.pos + rect.size * 0.5f;
}

// 从矩形中心沿 target 方向求矩形边界点
glm::vec2 rect_boundary_point(const xel::ui::Rect& rect, glm::vec2 target)
{
    const glm::vec2 center = rect_center(rect);
    const glm::vec2 d = target - center;
    const float adx = std::fabs(d.x);
    const float ady = std::fabs(d.y);
    if (adx < 1.0e-4f && ady < 1.0e-4f) return center;
    const float hx = rect.size.x * 0.5f;
    const float hy = rect.size.y * 0.5f;
    const float sx = adx > 1.0e-4f ? hx / adx : 1.0e9f;
    const float sy = ady > 1.0e-4f ? hy / ady : 1.0e9f;
    return center + d * std::min(sx, sy);
}

float distance_to_segment(glm::vec2 p, glm::vec2 a, glm::vec2 b)
{
    const glm::vec2 d = b - a;
    const float len2 = d.x * d.x + d.y * d.y;
    if (len2 < 1.0e-6f) {
        const glm::vec2 diff = p - a;
        return std::sqrt(diff.x * diff.x + diff.y * diff.y);
    }
    const float t = std::clamp(((p.x - a.x) * d.x + (p.y - a.y) * d.y) / len2, 0.0f, 1.0f);
    const glm::vec2 closest = a + d * t;
    const glm::vec2 diff = p - closest;
    return std::sqrt(diff.x * diff.x + diff.y * diff.y);
}

glm::vec2 cubic_bezier(glm::vec2 p0, glm::vec2 p1, glm::vec2 p2, glm::vec2 p3, float t)
{
    const float u = 1.0f - t;
    const float uu = u * u;
    const float tt = t * t;
    return uu * u * p0 + 3.0f * uu * t * p1 + 3.0f * u * tt * p2 + tt * t * p3;
}

struct LayerDef
{
    const char* key;
    const char* label;
};

const LayerDef* layer_defs(int& count)
{
    static const LayerDef defs[] = {
        {"src/core", "core"}, {"src/graphics", "graphics"}, {"src/model", "model"},
        {"src/events", "events"}, {"src/ui", "ui"}, {"src/platform", "platform"},
        {"src/backend", "backend"}, {"src/cosine", "cosine"}, {"src/export", "export"},
        {"test", "test"}, {"examples", "examples"}, {"interpreter", "interpreter"},
        {"tools", "tools"},
    };
    count = static_cast<int>(sizeof(defs) / sizeof(defs[0]));
    return defs;
}

int layer_rank_for_key(const std::string& key)
{
    int count = 0;
    const LayerDef* defs = layer_defs(count);
    for (int i = 0; i < count; ++i) {
        const std::string def_key = defs[i].key;
        if (key == def_key || key.rfind(def_key + "/", 0) == 0) return i;
    }
    return count;
}

std::string layer_label_for_rank(int rank)
{
    int count = 0;
    const LayerDef* defs = layer_defs(count);
    if (rank >= 0 && rank < count) return defs[rank].label;
    return "other";
}

bool contains_sorted(const std::vector<int>& ids, int value)
{
    return std::find(ids.begin(), ids.end(), value) != ids.end();
}

struct SccData
{
    std::vector<int> comp;
    int count = 0;
};

SccData compute_scc(int n, const std::vector<std::vector<int>>& adj)
{
    SccData result;
    result.comp.assign(static_cast<std::size_t>(n), 0);
    std::vector<int> index(static_cast<std::size_t>(n), -1);
    std::vector<int> low(static_cast<std::size_t>(n), 0);
    std::vector<int> stack;
    std::vector<unsigned char> on_stack(static_cast<std::size_t>(n), 0);
    int next_index = 0;
    int comp_count = 0;
    std::function<void(int)> dfs = [&](int v) {
        index[static_cast<std::size_t>(v)] = next_index;
        low[static_cast<std::size_t>(v)] = next_index;
        ++next_index;
        stack.push_back(v);
        on_stack[static_cast<std::size_t>(v)] = 1;
        for (int w : adj[static_cast<std::size_t>(v)]) {
            if (w < 0 || w >= n) continue;
            if (index[static_cast<std::size_t>(w)] == -1) {
                dfs(w);
                low[static_cast<std::size_t>(v)] = std::min(
                    low[static_cast<std::size_t>(v)], low[static_cast<std::size_t>(w)]);
            } else if (on_stack[static_cast<std::size_t>(w)]) {
                low[static_cast<std::size_t>(v)] = std::min(
                    low[static_cast<std::size_t>(v)], index[static_cast<std::size_t>(w)]);
            }
        }
        if (low[static_cast<std::size_t>(v)] == index[static_cast<std::size_t>(v)]) {
            while (!stack.empty()) {
                const int u = stack.back();
                stack.pop_back();
                on_stack[static_cast<std::size_t>(u)] = 0;
                result.comp[static_cast<std::size_t>(u)] = comp_count;
                if (u == v) break;
            }
            ++comp_count;
        }
    };
    for (int i = 0; i < n; ++i) {
        if (index[static_cast<std::size_t>(i)] == -1) dfs(i);
    }
    result.count = comp_count;
    return result;
}

struct ClusterStats
{
    int unused = 0;
    bool cycle = false;
    int incoming = 0;
    int outgoing = 0;
};

std::map<std::string, ClusterStats> collect_cluster_stats(
    const AnalysisResult& result,
    const std::function<std::string(const std::string&)>& key_of)
{
    std::map<std::string, ClusterStats> stats;
    for (const FileNode& node : result.nodes) {
        ClusterStats& s = stats[key_of(node.rel_path)];
        s.unused += node.semantic_unused;
        s.cycle = s.cycle || node.in_cycle;
    }
    const int n = static_cast<int>(result.nodes.size());
    for (const IncludeEdge& edge : result.edges) {
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0
            || edge.from >= n || edge.to >= n) {
            continue;
        }
        const std::string a = key_of(result.nodes[static_cast<std::size_t>(edge.from)].rel_path);
        const std::string b = key_of(result.nodes[static_cast<std::size_t>(edge.to)].rel_path);
        if (a == b) continue;
        stats[a].outgoing++;
        stats[b].incoming++;
    }
    return stats;
}
} // namespace

GraphCanvas::GraphCanvas()
{
    set_min_size({280.0f, 180.0f});
    set_preferred_size({800.0f, 560.0f});
}

void GraphCanvas::set_result(const AnalysisResult* result, bool preserve_view)
{
    const bool same_structure = result_ != nullptr && result != nullptr
        && result_->nodes.size() == result->nodes.size();
    result_ = result;
    if (!preserve_view || !same_structure) {
        selected_file_ = -1;
        selected_cluster_.clear();
        collapsed_clusters_.clear();
        pinned_positions_.clear();
        context_dir_.clear();
        fit_pending_ = true;
    }
    clear_edge_selection();
    hovered_item_ = -1;
    hovered_edge_ = -1;
    needs_layout_ = true;
    rebuild_layout();
}

void GraphCanvas::center_on_item(int index, int file_id, const std::string& cluster_key)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    const glm::vec2 center = rect_center(items_[static_cast<std::size_t>(index)].rect);
    clear_edge_selection();
    if (file_id >= 0) {
        selected_file_ = file_id;
        selected_cluster_.clear();
        if (mode_ == LayoutMode::Focus) {
            needs_layout_ = true;
            fit_pending_ = true;
            rebuild_layout();
            if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
            if (on_select_) on_select_(file_id);
            return;
        }
        zoom_ = std::max(zoom_, 1.0f);
        pan_ = bounds_.size * 0.5f - center * zoom_;
        fit_pending_ = false;
        if (on_select_) on_select_(file_id);
    } else {
        selected_file_ = -1;
        selected_cluster_ = cluster_key;
        zoom_ = std::max(zoom_, 1.0f);
        pan_ = bounds_.size * 0.5f - center * zoom_;
        fit_pending_ = false;
        if (on_cluster_selected_) on_cluster_selected_(cluster_key);
    }
}

bool GraphCanvas::focus_first_match()
{
    if (needs_layout_) rebuild_layout();
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[static_cast<std::size_t>(i)];
        if (!item.matches_search || item.aggregate) continue;
        if (item.file_id < 0 && item.cluster_key.empty()) continue;
        center_on_item(i, item.file_id, item.cluster_key);
        return true;
    }
    return false;
}

bool GraphCanvas::focus_next_match(bool forward)
{
    if (needs_layout_) rebuild_layout();
    if (search_.empty() || items_.empty()) return false;
    const int count = static_cast<int>(items_.size());
    int current = selected_item_index();
    if (current < 0 || current >= count) current = forward ? -1 : 0;
    for (int step = 1; step <= count; ++step) {
        const int idx = forward ? (current + step) % count
                                : (current - step + count * 2) % count;
        const Item& item = items_[static_cast<std::size_t>(idx)];
        if (!item.matches_search || item.aggregate) continue;
        if (item.file_id < 0 && item.cluster_key.empty()) continue;
        center_on_item(idx, item.file_id, item.cluster_key);
        return true;
    }
    return false;
}

void GraphCanvas::fit_visible()
{
    bool has = false;
    glm::vec2 lo{0.0f, 0.0f};
    glm::vec2 hi{0.0f, 0.0f};
    for (const Item& item : items_) {
        if (!search_.empty() && !item.matches_search) continue;
        const glm::vec2 p0 = item.rect.pos;
        const glm::vec2 p1 = item.rect.pos + item.rect.size;
        if (!has) {
            lo = p0;
            hi = p1;
            has = true;
        } else {
            lo = glm::min(lo, p0);
            hi = glm::max(hi, p1);
        }
    }
    if (!has) {
        fit();
        return;
    }
    const float margin = 36.0f;
    const float avail_w = std::max(1.0f, bounds_.size.x - margin * 2.0f);
    const float avail_h = std::max(1.0f, bounds_.size.y - margin * 2.0f);
    const glm::vec2 span = hi - lo;
    zoom_ = std::min(avail_w / std::max(1.0f, span.x), avail_h / std::max(1.0f, span.y));
    zoom_ = std::clamp(zoom_, 0.06f, 2.5f);
    const glm::vec2 center = (lo + hi) * 0.5f;
    pan_ = bounds_.size * 0.5f - center * zoom_;
    fit_pending_ = false;
}

void GraphCanvas::clear_pinned_positions()
{
    if (pinned_positions_.empty()) return;
    pinned_positions_.clear();
    needs_layout_ = true;
    rebuild_layout();
    fit_pending_ = true;
    if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
}

void GraphCanvas::set_show_aggregate_edges(bool show)
{
    if (aggregate_edges_ == show) return;
    aggregate_edges_ = show;
    clear_edge_selection();
    needs_layout_ = true;
    rebuild_layout();
}

void GraphCanvas::refresh_result()
{
    clear_edge_selection();
    hovered_edge_ = -1;
    needs_layout_ = true;
    rebuild_layout();
}

void GraphCanvas::set_layout_mode(LayoutMode mode)
{
    if (mode_ == mode) return;
    clear_edge_selection();
    mode_ = mode;
    selected_cluster_.clear();
    hovered_item_ = -1;
    hovered_edge_ = -1;
    needs_layout_ = true;
    fit_pending_ = true;
    rebuild_layout();
    if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
}

void GraphCanvas::clear_edge_selection()
{
    if (selected_edge_ < 0) return;
    selected_edge_ = -1;
    if (on_edge_select_) on_edge_select_(EdgeSelection{});
}

GraphCanvas::EdgeSelection GraphCanvas::make_edge_selection(int edge_index) const
{
    EdgeSelection selection;
    if (edge_index < 0 || edge_index >= static_cast<int>(edges_.size())) return selection;
    const DrawEdge& edge = edges_[static_cast<std::size_t>(edge_index)];
    if (edge.from < 0 || edge.to < 0 || edge.from >= static_cast<int>(items_.size())
        || edge.to >= static_cast<int>(items_.size())) {
        return selection;
    }
    const Item& a = items_[static_cast<std::size_t>(edge.from)];
    const Item& b = items_[static_cast<std::size_t>(edge.to)];
    selection.include_index = edge.include_index;
    selection.from_file = a.file_id;
    selection.to_file = b.file_id;
    selection.count = edge.count;
    selection.unused = edge.unused;
    selection.from_label = a.full_label.empty() ? a.label : a.full_label;
    selection.to_label = b.full_label.empty() ? b.label : b.full_label;
    return selection;
}

void GraphCanvas::select_edge(int edge_index)
{
    if (edge_index < 0 || edge_index >= static_cast<int>(edges_.size())) {
        clear_edge_selection();
        return;
    }
    selected_edge_ = edge_index;
    if (on_edge_select_) on_edge_select_(make_edge_selection(edge_index));
}

bool GraphCanvas::select_include_edge(int include_index)
{
    if (needs_layout_) rebuild_layout();
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        if (edges_[static_cast<std::size_t>(i)].include_index == include_index) {
            select_edge(i);
            return true;
        }
    }
    return false;
}

void GraphCanvas::set_search(std::string query)
{
    search_ = lower_copy(std::move(query));
    for (Item& item : items_) {
        if (search_.empty()) {
            item.matches_search = true;
            continue;
        }
        const std::string hay = lower_copy(item.label + " " + item.full_label + " " + item.cluster_key);
        item.matches_search = hay.find(search_) != std::string::npos;
    }
}

void GraphCanvas::set_selected_file(int file_id)
{
    selected_file_ = file_id;
    if (file_id >= 0) selected_cluster_.clear();
    clear_edge_selection();
    hovered_edge_ = -1;
    if (mode_ == LayoutMode::Focus) {
        needs_layout_ = true;
        fit_pending_ = true;
        rebuild_layout();
        if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
    }
}

int GraphCanvas::selected_item_index() const
{
    if (selected_file_ >= 0) {
        const auto it = file_to_item_.find(selected_file_);
        if (it != file_to_item_.end()) return it->second;
    } else if (!selected_cluster_.empty()) {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const Item& item = items_[static_cast<std::size_t>(i)];
            if (item.cluster_key == selected_cluster_ && item.file_id < 0 && !item.aggregate) {
                return i;
            }
        }
    }
    return -1;
}

bool GraphCanvas::edge_is_drawable(const DrawEdge& edge, int selected_item, int hovered_item) const
{
    if (edge.from < 0 || edge.to < 0 || edge.from >= static_cast<int>(items_.size())
        || edge.to >= static_cast<int>(items_.size())) {
        return false;
    }
    const bool related = selected_item >= 0 && (edge.from == selected_item || edge.to == selected_item);
    const bool hovered = hovered_item >= 0 && (edge.from == hovered_item || edge.to == hovered_item);
    if (!show_all_edges_ && (mode_ == LayoutMode::Files || mode_ == LayoutMode::FileLayers)
        && !related && !hovered) {
        return false;
    }
    return true;
}

bool GraphCanvas::cluster_rect_for_item(const Item& item, xel::ui::Rect& rect) const
{
    if (item.file_id < 0 && !item.aggregate) {
        rect = item.rect;
        return true;
    }
    for (const ClusterBox& box : cluster_boxes_) {
        if (box.key == item.cluster_key) {
            rect = box.rect;
            return true;
        }
    }
    return false;
}

std::string GraphCanvas::item_pin_key(const Item& item) const
{
    if (item.aggregate) return {};
    if (item.file_id >= 0 && result_ != nullptr
        && item.file_id < static_cast<int>(result_->nodes.size())) {
        return result_->nodes[static_cast<std::size_t>(item.file_id)].rel_path;
    }
    if (!item.cluster_key.empty()) return "cluster:" + item.cluster_key;
    return {};
}

void GraphCanvas::apply_pinned_positions()
{
    if (pinned_positions_.empty()) return;
    for (Item& item : items_) {
        const std::string key = item_pin_key(item);
        if (key.empty()) continue;
        const auto it = pinned_positions_.find(key);
        if (it != pinned_positions_.end()) item.rect.pos = it->second;
    }
}

void GraphCanvas::recompute_world_bounds()
{
    bool has = false;
    glm::vec2 lo{0.0f, 0.0f};
    glm::vec2 hi{0.0f, 0.0f};
    auto add = [&](const xel::ui::Rect& rect) {
        const glm::vec2 p0 = rect.pos;
        const glm::vec2 p1 = rect.pos + rect.size;
        if (!has) {
            lo = p0;
            hi = p1;
            has = true;
        } else {
            lo = glm::min(lo, p0);
            hi = glm::max(hi, p1);
        }
    };
    for (const LayerBand& band : layer_bands_) add(band.rect);
    for (const ClusterBox& box : cluster_boxes_) add(box.rect);
    for (const Item& item : items_) add(item.rect);
    if (has) {
        world_min_ = lo;
        world_max_ = hi;
    } else {
        world_min_ = {0.0f, 0.0f};
        world_max_ = {0.0f, 0.0f};
    }
}

xel::ui::Rect GraphCanvas::minimap_rect() const
{
    if (bounds_.size.x < 320.0f || bounds_.size.y < 220.0f) return {};
    const float w = 150.0f;
    const float h = 96.0f;
    return {{bounds_.pos.x + bounds_.size.x - w - 12.0f,
             bounds_.pos.y + bounds_.size.y - h - 34.0f},
            {w, h}};
}

void GraphCanvas::minimap_transform(float& scale, glm::vec2& offset) const
{
    const xel::ui::Rect mini = minimap_rect();
    const float pad = 6.0f;
    const glm::vec2 span{std::max(1.0f, world_max_.x - world_min_.x),
                         std::max(1.0f, world_max_.y - world_min_.y)};
    const float avail_w = std::max(1.0f, mini.size.x - pad * 2.0f);
    const float avail_h = std::max(1.0f, mini.size.y - pad * 2.0f);
    scale = std::min(avail_w / span.x, avail_h / span.y);
    if (scale <= 0.0f || !std::isfinite(scale)) scale = 1.0f;
    offset = mini.pos + glm::vec2{pad, pad}
        + (glm::vec2{avail_w, avail_h} - span * scale) * 0.5f
        - world_min_ * scale;
}

bool GraphCanvas::minimap_to_world(glm::vec2 view_pos, glm::vec2& world) const
{
    const xel::ui::Rect mini = minimap_rect();
    if (mini.size.x <= 0.0f || !mini.contains(view_pos)) return false;
    float scale = 1.0f;
    glm::vec2 offset{0.0f, 0.0f};
    minimap_transform(scale, offset);
    world = (view_pos - offset) / std::max(0.0001f, scale);
    return true;
}

GraphCanvas::EdgePath GraphCanvas::edge_path(int edge_index) const
{
    EdgePath out;
    if (edge_index < 0 || edge_index >= static_cast<int>(edges_.size())) return out;
    const DrawEdge& edge = edges_[static_cast<std::size_t>(edge_index)];
    if (edge.from < 0 || edge.to < 0 || edge.from >= static_cast<int>(items_.size())
        || edge.to >= static_cast<int>(items_.size())) {
        return out;
    }
    const Item& a = items_[static_cast<std::size_t>(edge.from)];
    const Item& b = items_[static_cast<std::size_t>(edge.to)];
    const glm::vec2 ca = rect_center(a.rect);
    const glm::vec2 cb = rect_center(b.rect);
    const glm::vec2 dir = cb - ca;
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    if (len < 1.0e-3f) return out;
    glm::vec2 p0 = rect_boundary_point(a.rect, cb);
    glm::vec2 p3 = rect_boundary_point(b.rect, ca);
    if (p0.x == ca.x && p0.y == ca.y) p0 = ca;
    if (p3.x == cb.x && p3.y == cb.y) p3 = cb;

    auto sample_cubic = [&](glm::vec2 c0, glm::vec2 c1, glm::vec2 c2, glm::vec2 c3) {
        const int segments = edges_.size() > static_cast<std::size_t>(kVeryDenseEdgeThreshold) ? 2
            : (edges_.size() > static_cast<std::size_t>(kDenseEdgeThreshold) ? 4 : 8);
        for (int i = 0; i <= segments; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segments);
            out.points[static_cast<std::size_t>(i)] = cubic_bezier(c0, c1, c2, c3, t);
        }
        out.count = segments + 1;
    };
    auto straight = [&]() {
        out.points[0] = p0;
        out.points[1] = p3;
        out.count = 2;
    };
    if (!curved_edges_) {
        straight();
        return out;
    }

    if (mode_ == LayoutMode::Clusters || mode_ == LayoutMode::Layers) {
        const glm::vec2 unit = dir / len;
        const glm::vec2 normal{-unit.y, unit.x};
        const float bend = std::clamp(len * 0.085f, 9.0f, 52.0f);
        const float sign = edge.from < edge.to ? 1.0f : -1.0f;
        const glm::vec2 c1 = p0 + dir * 0.30f + normal * (bend * sign);
        const glm::vec2 c2 = p0 + dir * 0.70f + normal * (bend * sign);
        sample_cubic(p0, c1, c2, p3);
    } else if (mode_ == LayoutMode::Files && a.cluster_key != b.cluster_key) {
        xel::ui::Rect ra;
        xel::ui::Rect rb;
        if (cluster_rect_for_item(a, ra) && cluster_rect_for_item(b, rb)) {
            // 用实际源/目标节点位置分配 cluster 边界锚点 避免同一 cluster 对端口完全重叠
            const glm::vec2 anchor_a = rect_boundary_point(ra, rect_center(b.rect));
            const glm::vec2 anchor_b = rect_boundary_point(rb, rect_center(a.rect));
            p0 = rect_boundary_point(a.rect, anchor_a);
            p3 = rect_boundary_point(b.rect, anchor_b);
            sample_cubic(p0, anchor_a, anchor_b, p3);
        } else {
            straight();
        }
    } else if (mode_ == LayoutMode::FileLayers && std::fabs(cb.x - ca.x) < 1.0f) {
        // 同列循环/SCC 边用弧线区分
        const glm::vec2 unit = dir / len;
        const glm::vec2 normal{-unit.y, unit.x};
        const float bend = std::clamp(len * 0.25f, 18.0f, 42.0f);
        const float sign = edge.from < edge.to ? 1.0f : -1.0f;
        const glm::vec2 c1 = p0 + dir * 0.30f + normal * (bend * sign);
        const glm::vec2 c2 = p0 + dir * 0.70f + normal * (bend * sign);
        sample_cubic(p0, c1, c2, p3);
    } else {
        straight();
    }
    return out;
}

void GraphCanvas::rebuild_layout()
{
    if (!needs_layout_) return;
    needs_layout_ = false;
    items_.clear();
    cluster_boxes_.clear();
    layer_bands_.clear();
    column_bands_.clear();
    edges_.clear();
    file_to_item_.clear();
    selected_edge_ = -1;
    hovered_edge_ = -1;
    focus_center_valid_ = false;
    if (result_ == nullptr) return;
    if (mode_ == LayoutMode::Clusters) rebuild_cluster_layout();
    else if (mode_ == LayoutMode::Layers) rebuild_layer_layout();
    else if (mode_ == LayoutMode::Files) rebuild_file_layout();
    else if (mode_ == LayoutMode::FileLayers) rebuild_file_layers_layout();
    else rebuild_focus_layout();
    apply_pinned_positions();
    for (Item& item : items_) {
        if (search_.empty()) {
            item.matches_search = true;
        } else {
            const std::string hay =
                lower_copy(item.label + " " + item.full_label + " " + item.cluster_key);
            item.matches_search = hay.find(search_) != std::string::npos;
        }
    }
    recompute_world_bounds();
}

std::string GraphCanvas::cluster_key_for(const std::string& rel_path) const
{
    const std::size_t first = rel_path.find('/');
    if (first == std::string::npos) return "(root)";
    const std::string top = rel_path.substr(0, first);
    if (top == "src" || top == "examples") {
        const std::size_t second = rel_path.find('/', first + 1);
        if (second != std::string::npos) {
            return rel_path.substr(0, second);
        }
    }
    return top;
}

void GraphCanvas::rebuild_cluster_layout()
{
    if (result_ == nullptr) return;
    std::map<std::string, std::vector<int>> groups;
    for (const FileNode& node : result_->nodes) {
        groups[cluster_key_for(node.rel_path)].push_back(node.id);
    }
    const auto stats = collect_cluster_stats(*result_, [this](const std::string& path) {
        return cluster_key_for(path);
    });
    const float shelf_max_width = 1500.0f;
    const float gap_x = 28.0f;
    const float gap_y = 24.0f;
    float cursor_x = 40.0f;
    float cursor_y = 40.0f;
    float row_height = 0.0f;
    std::vector<std::string> cluster_keys;
    cluster_keys.reserve(groups.size());
    for (const auto& [key, files] : groups) {
        (void)files;
        cluster_keys.push_back(key);
    }
    std::sort(cluster_keys.begin(), cluster_keys.end(), [&](const std::string& a, const std::string& b) {
        const int ra = layer_rank_for_key(a);
        const int rb = layer_rank_for_key(b);
        if (ra != rb) return ra < rb;
        const ClusterStats sa = stats.count(a) ? stats.at(a) : ClusterStats{};
        const ClusterStats sb = stats.count(b) ? stats.at(b) : ClusterStats{};
        const int wa = sa.incoming + sa.outgoing;
        const int wb = sb.incoming + sb.outgoing;
        if (wa != wb) return wa > wb;
        return a < b;
    });
    std::unordered_map<std::string, int> cluster_to_item;
    for (const std::string& key : cluster_keys) {
        const auto files_it = groups.find(key);
        const int count = files_it == groups.end() ? 0 : static_cast<int>(files_it->second.size());
        const auto st_it = stats.find(key);
        const ClusterStats st = st_it == stats.end() ? ClusterStats{} : st_it->second;
        const float w = std::clamp(170.0f + 26.0f * std::sqrt(static_cast<float>(count)),
                                   190.0f, 360.0f);
        const float h = std::clamp(70.0f + 8.0f * std::sqrt(static_cast<float>(count)),
                                   78.0f, 140.0f);
        if (cursor_x > 40.0f && cursor_x + w > shelf_max_width) {
            cursor_x = 40.0f;
            cursor_y += row_height + gap_y;
            row_height = 0.0f;
        }
        Item item;
        item.file_id = -1;
        item.cluster_key = key;
        item.label = key + "  [" + std::to_string(count) + "]";
        item.full_label = key;
        item.header = false;
        item.unused = st.unused;
        item.cycle = st.cycle;
        item.file_count = count;
        item.incoming_edges = st.incoming;
        item.outgoing_edges = st.outgoing;
        item.rect = {{cursor_x, cursor_y}, {w, h}};
        cluster_to_item[key] = static_cast<int>(items_.size());
        items_.push_back(std::move(item));
        cursor_x += w + gap_x;
        row_height = std::max(row_height, h);
    }

    struct Aggregate
    {
        int count = 0;
        int unused = 0;
    };
    std::map<std::pair<int, int>, Aggregate> aggregate;
    for (const IncludeEdge& edge : result_->edges) {
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
        if (edge.from >= static_cast<int>(result_->nodes.size())
            || edge.to >= static_cast<int>(result_->nodes.size())) {
            continue;
        }
        const std::string a = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.from)].rel_path);
        const std::string b = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.to)].rel_path);
        if (a == b) continue;
        const auto ia = cluster_to_item.find(a);
        const auto ib = cluster_to_item.find(b);
        if (ia == cluster_to_item.end() || ib == cluster_to_item.end()) continue;
        Aggregate& agg = aggregate[{ia->second, ib->second}];
        ++agg.count;
        if (edge.semantic_unused) ++agg.unused;
    }
    for (const auto& [pair, agg] : aggregate) {
        DrawEdge edge;
        edge.from = pair.first;
        edge.to = pair.second;
        edge.count = agg.count;
        edge.unused = agg.unused;
        edge.include_index = -1;
        edges_.push_back(edge);
    }

    world_min_ = {0.0f, 0.0f};
    world_max_ = {0.0f, 0.0f};
    for (const Item& item : items_) {
        world_max_.x = std::max(world_max_.x, item.rect.pos.x + item.rect.size.x);
        world_max_.y = std::max(world_max_.y, item.rect.pos.y + item.rect.size.y);
    }
}

void GraphCanvas::rebuild_layer_layout()
{
    if (result_ == nullptr) return;
    std::map<std::string, std::vector<int>> groups;
    for (const FileNode& node : result_->nodes) {
        groups[cluster_key_for(node.rel_path)].push_back(node.id);
    }
    const auto stats = collect_cluster_stats(*result_, [this](const std::string& path) {
        return cluster_key_for(path);
    });
    std::map<int, std::vector<std::string>> layers;
    for (const auto& [key, files] : groups) {
        (void)files;
        layers[layer_rank_for_key(key)].push_back(key);
    }
    auto degree_of = [&](const std::string& key) {
        const ClusterStats st = stats.count(key) ? stats.at(key) : ClusterStats{};
        return st.incoming + st.outgoing;
    };
    std::map<std::string, std::map<std::string, int>> neighbors;
    for (const IncludeEdge& edge : result_->edges) {
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
        if (edge.from >= static_cast<int>(result_->nodes.size())
            || edge.to >= static_cast<int>(result_->nodes.size())) {
            continue;
        }
        const std::string a = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.from)].rel_path);
        const std::string b = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.to)].rel_path);
        if (a == b) continue;
        neighbors[a][b]++;
        neighbors[b][a]++;
    }
    for (auto& [rank, keys] : layers) {
        std::sort(keys.begin(), keys.end(), [&](const std::string& a, const std::string& b) {
            const int wa = degree_of(a);
            const int wb = degree_of(b);
            if (wa != wb) return wa > wb;
            return a < b;
        });
    }
    std::map<std::string, double> position;
    auto update_positions = [&](const std::vector<std::string>& keys) {
        const double denom = keys.size() > 1 ? static_cast<double>(keys.size() - 1) : 1.0;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            position[keys[i]] = keys.size() > 1 ? static_cast<double>(i) / denom : 0.5;
        }
    };
    for (const auto& [rank, keys] : layers) {
        (void)rank;
        update_positions(keys);
    }
    auto sort_layer_by_barycenter = [&](int rank, std::vector<std::string>& keys) {
        std::vector<std::pair<double, std::string>> scored;
        scored.reserve(keys.size());
        for (const std::string& key : keys) {
            double sum = 0.0;
            int weight = 0;
            const auto nb_it = neighbors.find(key);
            if (nb_it != neighbors.end()) {
                for (const auto& [other, w] : nb_it->second) {
                    if (layer_rank_for_key(other) == rank) continue;
                    const auto pos_it = position.find(other);
                    if (pos_it == position.end()) continue;
                    sum += static_cast<double>(w) * pos_it->second;
                    weight += w;
                }
            }
            const double score = weight > 0 ? sum / static_cast<double>(weight)
                                             : position[key];
            scored.push_back({score, key});
        }
        std::sort(scored.begin(), scored.end(), [&](const auto& a, const auto& b) {
            if (std::fabs(a.first - b.first) > 1.0e-6) return a.first < b.first;
            const int wa = degree_of(a.second);
            const int wb = degree_of(b.second);
            if (wa != wb) return wa > wb;
            return a.second < b.second;
        });
        for (std::size_t i = 0; i < keys.size(); ++i) keys[i] = scored[i].second;
        update_positions(keys);
    };
    for (int sweep = 0; sweep < 3; ++sweep) {
        if ((sweep & 1) == 0) {
            for (auto& [rank, keys] : layers) sort_layer_by_barycenter(rank, keys);
        } else {
            for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
                sort_layer_by_barycenter(it->first, it->second);
            }
        }
    }

    const float band_max_right = 1450.0f;
    float cursor_y = 32.0f;
    std::unordered_map<std::string, int> cluster_to_item;
    for (auto& [rank, keys] : layers) {
        const float band_top = cursor_y;
        float cursor_x = 58.0f;
        float card_y = band_top + 28.0f;
        float row_height = 0.0f;
        float max_right = cursor_x;
        for (const std::string& key : keys) {
            const auto files_it = groups.find(key);
            const int count = files_it == groups.end() ? 0 : static_cast<int>(files_it->second.size());
            const ClusterStats st = stats.count(key) ? stats.at(key) : ClusterStats{};
            const float w = std::clamp(170.0f + 24.0f * std::sqrt(static_cast<float>(count)),
                                       190.0f, 340.0f);
            const float h = std::clamp(72.0f + 7.0f * std::sqrt(static_cast<float>(count)),
                                       78.0f, 132.0f);
            if (cursor_x > 58.0f && cursor_x + w > band_max_right) {
                cursor_x = 58.0f;
                card_y += row_height + 16.0f;
                row_height = 0.0f;
            }
            Item item;
            item.file_id = -1;
            item.cluster_key = key;
            item.label = key + "  [" + std::to_string(count) + "]";
            item.full_label = key;
            item.header = false;
            item.unused = st.unused;
            item.cycle = st.cycle;
            item.file_count = count;
            item.incoming_edges = st.incoming;
            item.outgoing_edges = st.outgoing;
            item.rect = {{cursor_x, card_y}, {w, h}};
            cluster_to_item[key] = static_cast<int>(items_.size());
            items_.push_back(std::move(item));
            max_right = std::max(max_right, cursor_x + w);
            row_height = std::max(row_height, h);
            cursor_x += w + 32.0f;
        }
        const float bottom = card_y + row_height;
        LayerBand band;
        band.label = layer_label_for_rank(rank);
        band.rect = {{24.0f, band_top}, {max_right - 24.0f + 22.0f, bottom - band_top + 14.0f}};
        layer_bands_.push_back(std::move(band));
        cursor_y = bottom + 14.0f + 18.0f;
    }

    struct Aggregate
    {
        int count = 0;
        int unused = 0;
    };
    std::map<std::pair<int, int>, Aggregate> aggregate;
    for (const IncludeEdge& edge : result_->edges) {
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
        if (edge.from >= static_cast<int>(result_->nodes.size())
            || edge.to >= static_cast<int>(result_->nodes.size())) {
            continue;
        }
        const std::string a = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.from)].rel_path);
        const std::string b = cluster_key_for(result_->nodes[static_cast<std::size_t>(edge.to)].rel_path);
        if (a == b) continue;
        const auto ia = cluster_to_item.find(a);
        const auto ib = cluster_to_item.find(b);
        if (ia == cluster_to_item.end() || ib == cluster_to_item.end()) continue;
        Aggregate& agg = aggregate[{ia->second, ib->second}];
        ++agg.count;
        if (edge.semantic_unused) ++agg.unused;
    }
    for (const auto& [pair, agg] : aggregate) {
        DrawEdge edge;
        edge.from = pair.first;
        edge.to = pair.second;
        edge.count = agg.count;
        edge.unused = agg.unused;
        edge.include_index = -1;
        edges_.push_back(edge);
    }
    world_min_ = {0.0f, 0.0f};
    world_max_ = {0.0f, 0.0f};
    for (const LayerBand& band : layer_bands_) {
        world_max_.x = std::max(world_max_.x, band.rect.pos.x + band.rect.size.x);
        world_max_.y = std::max(world_max_.y, band.rect.pos.y + band.rect.size.y);
    }
    for (const Item& item : items_) {
        world_max_.x = std::max(world_max_.x, item.rect.pos.x + item.rect.size.x);
        world_max_.y = std::max(world_max_.y, item.rect.pos.y + item.rect.size.y);
    }
}

void GraphCanvas::toggle_cluster_collapsed(const std::string& key)
{
    set_cluster_collapsed(key, !cluster_collapsed(key));
}

void GraphCanvas::set_cluster_collapsed(const std::string& key, bool collapsed)
{
    const bool current = collapsed_clusters_.count(key) > 0;
    if (current == collapsed) return;
    if (collapsed) collapsed_clusters_.insert(key);
    else collapsed_clusters_.erase(key);
    needs_layout_ = true;
    rebuild_layout();
    fit_pending_ = true;
    if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
}

std::vector<std::pair<std::string, std::string>> GraphCanvas::breadcrumb_segments() const
{
    std::string path;
    if (!selected_cluster_.empty()) {
        path = selected_cluster_;
    } else if (result_ != nullptr && selected_file_ >= 0
               && selected_file_ < static_cast<int>(result_->nodes.size())) {
        path = result_->nodes[static_cast<std::size_t>(selected_file_)].rel_path;
    } else if (!context_dir_.empty()) {
        path = context_dir_;
    }
    while (!path.empty() && (path.front() == '/' || path.front() == '\\')) path.erase(path.begin());
    while (!path.empty() && (path.back() == '/' || path.back() == '\\')) path.pop_back();
    std::vector<std::pair<std::string, std::string>> out;
    std::string prefix;
    std::size_t start = 0;
    while (start < path.size()) {
        std::size_t slash = path.find_first_of("/\\", start);
        if (slash == std::string::npos) slash = path.size();
        const std::string part = path.substr(start, slash - start);
        if (!part.empty()) {
            if (!prefix.empty()) prefix.push_back('/');
            prefix += part;
            out.push_back({part, prefix});
        }
        start = slash + 1;
    }
    return out;
}

std::vector<GraphCanvas::BreadcrumbHit> GraphCanvas::breadcrumb_hits() const
{
    std::vector<BreadcrumbHit> hits;
    const float y = bounds_.pos.y + 8.0f;
    float x = bounds_.pos.x + 12.0f;
    auto add = [&](const std::string& label, const std::string& path) {
        const float w = label.size() * 7.4f + 14.0f;
        hits.push_back({label, path, {{x, y}, {w, 24.0f}}});
        x += w + 10.0f;
    };
    add("All", "");
    for (const auto& [label, path] : breadcrumb_segments()) add(label, path);
    return hits;
}

xel::ui::Rect GraphCanvas::breadcrumb_bar_rect() const
{
    const auto hits = breadcrumb_hits();
    if (hits.empty()) return {};
    const float left = hits.front().rect.pos.x - 6.0f;
    const float top = hits.front().rect.pos.y - 2.0f;
    const float right = hits.back().rect.pos.x + hits.back().rect.size.x + 2.0f;
    return {{left, top}, {std::max(0.0f, right - left), 28.0f}};
}

void GraphCanvas::rebuild_file_layout()
{
    if (result_ == nullptr) return;
    std::map<std::string, std::vector<int>> groups;
    for (const FileNode& node : result_->nodes) {
        groups[cluster_key_for(node.rel_path)].push_back(node.id);
    }
    const auto stats = collect_cluster_stats(*result_, [this](const std::string& path) {
        return cluster_key_for(path);
    });

    const float pad = 12.0f;
    const float header_h = 24.0f;
    const float cell_w = 172.0f;
    const float cell_h = 23.0f;
    const float gap_x = 8.0f;
    const float gap_y = 4.0f;
    const float shelf_max_width = 1840.0f;
    float cursor_x = 40.0f;
    float cursor_y = 40.0f;
    float row_height = 0.0f;

    std::vector<std::string> ordered_keys;
    ordered_keys.reserve(groups.size());
    for (const auto& [key, files] : groups) {
        (void)files;
        ordered_keys.push_back(key);
    }
    std::sort(ordered_keys.begin(), ordered_keys.end(), [&](const std::string& a, const std::string& b) {
        const int ra = layer_rank_for_key(a);
        const int rb = layer_rank_for_key(b);
        if (ra != rb) return ra < rb;
        const ClusterStats sa = stats.count(a) ? stats.at(a) : ClusterStats{};
        const ClusterStats sb = stats.count(b) ? stats.at(b) : ClusterStats{};
        const int wa = sa.incoming + sa.outgoing;
        const int wb = sb.incoming + sb.outgoing;
        if (wa != wb) return wa > wb;
        return a < b;
    });
    for (const std::string& key : ordered_keys) {
        auto files_it = groups.find(key);
        if (files_it == groups.end()) continue;
        auto& files = files_it->second;
        std::sort(files.begin(), files.end(), [&](int a, int b) {
            const FileNode& na = result_->nodes[static_cast<std::size_t>(a)];
            const FileNode& nb = result_->nodes[static_cast<std::size_t>(b)];
            const int da = na.incoming + na.outgoing;
            const int db = nb.incoming + nb.outgoing;
            if (da != db) return da > db;
            return na.rel_path < nb.rel_path;
        });
        const int count = static_cast<int>(files.size());
        const int cols = std::min(4, std::max(1, static_cast<int>(std::ceil(
            std::sqrt(static_cast<double>(std::max(1, count)))))));
        const int rows = (count + cols - 1) / cols;
        const float box_w = pad * 2.0f + static_cast<float>(cols) * cell_w
            + static_cast<float>(cols - 1) * gap_x;
        const float box_h = pad * 2.0f + header_h + static_cast<float>(rows) * cell_h
            + static_cast<float>(std::max(0, rows - 1)) * gap_y;
        const auto st_it = stats.find(key);
        const ClusterStats st = st_it == stats.end() ? ClusterStats{} : st_it->second;
        const bool collapsed = collapsed_clusters_.count(key) > 0;
        const float card_w = collapsed
            ? std::clamp(220.0f + 14.0f * std::sqrt(static_cast<float>(count)), 240.0f, 380.0f)
            : box_w;
        const float card_h = collapsed ? 74.0f : box_h;
        if (cursor_x > 40.0f && cursor_x + card_w > shelf_max_width) {
            cursor_x = 40.0f;
            cursor_y += row_height + 30.0f;
            row_height = 0.0f;
        }
        if (collapsed) {
            Item item;
            item.file_id = -1;
            item.cluster_key = key;
            item.label = key + "  [" + std::to_string(count) + "]  [+]";
            item.full_label = key;
            item.unused = st.unused;
            item.cycle = st.cycle;
            item.collapsed = true;
            item.file_count = count;
            item.incoming_edges = st.incoming;
            item.outgoing_edges = st.outgoing;
            item.rect = {{cursor_x, cursor_y}, {card_w, card_h}};
            const int idx = static_cast<int>(items_.size());
            for (int file_id : files) file_to_item_[file_id] = idx;
            items_.push_back(std::move(item));
            cursor_x += card_w + 30.0f;
            row_height = std::max(row_height, card_h);
            continue;
        }
        ClusterBox box;
        box.key = key;
        box.rect = {{cursor_x, cursor_y}, {box_w, box_h}};
        box.count = count;
        box.unused = st.unused;
        box.incoming_edges = st.incoming;
        box.outgoing_edges = st.outgoing;
        box.cycle = st.cycle;
        cluster_boxes_.push_back(box);

        for (int k = 0; k < count; ++k) {
            const int file_id = files[static_cast<std::size_t>(k)];
            const FileNode& node = result_->nodes[static_cast<std::size_t>(file_id)];
            const int col = k % cols;
            const int row = k / cols;
            Item item;
            item.file_id = file_id;
            item.cluster_key = key;
            item.label = basename_of(node.rel_path);
            item.full_label = node.rel_path;
            item.header = node.kind == NodeKind::Header;
            item.unused = node.semantic_unused;
            item.cycle = node.in_cycle;
            item.incoming_edges = node.incoming;
            item.outgoing_edges = node.outgoing;
            const float degree = static_cast<float>(node.incoming + node.outgoing);
            const float node_w = std::clamp(136.0f + 7.0f * std::sqrt(degree), 136.0f, cell_w);
            const float cell_x = cursor_x + pad + static_cast<float>(col) * (cell_w + gap_x);
            item.rect = {{cell_x + (cell_w - node_w) * 0.5f,
                          cursor_y + pad + header_h + static_cast<float>(row) * (cell_h + gap_y)},
                         {node_w, cell_h}};
            file_to_item_[file_id] = static_cast<int>(items_.size());
            items_.push_back(std::move(item));
        }
        cursor_x += box_w + 30.0f;
        row_height = std::max(row_height, box_h);
    }

    if (aggregate_edges_) {
        struct FileAgg
        {
            int count = 0;
            int unused = 0;
            int include_index = -1;
        };
        std::map<std::pair<int, int>, FileAgg> agg;
        for (int i = 0; i < static_cast<int>(result_->edges.size()); ++i) {
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(i)];
            if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
            const auto a = file_to_item_.find(edge.from);
            const auto b = file_to_item_.find(edge.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            FileAgg& item = agg[{a->second, b->second}];
            if (item.count == 0) item.include_index = i;
            item.count++;
            if (edge.semantic_unused) item.unused++;
        }
        for (const auto& [pair, item] : agg) {
            DrawEdge de;
            de.from = pair.first;
            de.to = pair.second;
            de.count = item.count;
            de.unused = item.unused;
            de.include_index = item.count == 1 ? item.include_index : -1;
            edges_.push_back(de);
        }
    } else {
        for (int i = 0; i < static_cast<int>(result_->edges.size()); ++i) {
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(i)];
            if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
            const auto a = file_to_item_.find(edge.from);
            const auto b = file_to_item_.find(edge.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            DrawEdge de;
            de.from = a->second;
            de.to = b->second;
            de.count = 1;
            de.unused = edge.semantic_unused ? 1 : 0;
            de.include_index = i;
            edges_.push_back(de);
        }
    }

    world_min_ = {0.0f, 0.0f};
    world_max_ = {0.0f, 0.0f};
    for (const ClusterBox& box : cluster_boxes_) {
        world_max_.x = std::max(world_max_.x, box.rect.pos.x + box.rect.size.x);
        world_max_.y = std::max(world_max_.y, box.rect.pos.y + box.rect.size.y);
    }
    for (const Item& item : items_) {
        world_max_.x = std::max(world_max_.x, item.rect.pos.x + item.rect.size.x);
        world_max_.y = std::max(world_max_.y, item.rect.pos.y + item.rect.size.y);
    }
}

void GraphCanvas::rebuild_file_layers_layout()
{
    if (result_ == nullptr || result_->nodes.empty()) return;
    const int n = static_cast<int>(result_->nodes.size());
    std::vector<std::vector<int>> out_adj(static_cast<std::size_t>(n));
    std::vector<std::vector<int>> neighbors(static_cast<std::size_t>(n));
    struct ProjectEdge
    {
        int from = -1;
        int to = -1;
        int index = -1;
    };
    std::vector<ProjectEdge> project_edges;
    for (int i = 0; i < static_cast<int>(result_->edges.size()); ++i) {
        const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(i)];
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0
            || edge.from >= n || edge.to >= n) {
            continue;
        }
        project_edges.push_back({edge.from, edge.to, i});
        out_adj[static_cast<std::size_t>(edge.from)].push_back(edge.to);
        if (edge.from != edge.to) {
            neighbors[static_cast<std::size_t>(edge.from)].push_back(edge.to);
            neighbors[static_cast<std::size_t>(edge.to)].push_back(edge.from);
        }
    }
    auto dedup = [](std::vector<int>& ids) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    };
    for (auto& ids : out_adj) dedup(ids);
    for (auto& ids : neighbors) dedup(ids);

    // 1. SCC 凝聚：循环依赖文件落在同一层
    const SccData scc = compute_scc(n, out_adj);
    std::vector<std::vector<int>> comp_adj(static_cast<std::size_t>(scc.count));
    for (const ProjectEdge& edge : project_edges) {
        const int ca = scc.comp[static_cast<std::size_t>(edge.from)];
        const int cb = scc.comp[static_cast<std::size_t>(edge.to)];
        if (ca == cb) continue;
        // 依赖方向反向成从左到右的布局方向：被依赖文件 -> 依赖方
        comp_adj[static_cast<std::size_t>(cb)].push_back(ca);
    }
    for (auto& ids : comp_adj) dedup(ids);
    std::vector<int> indeg(static_cast<std::size_t>(scc.count), 0);
    for (const auto& ids : comp_adj) {
        for (int w : ids) ++indeg[static_cast<std::size_t>(w)];
    }
    std::vector<int> comp_layer(static_cast<std::size_t>(scc.count), 0);
    std::queue<int> queue;
    for (int c = 0; c < scc.count; ++c) {
        if (indeg[static_cast<std::size_t>(c)] == 0) queue.push(c);
    }
    while (!queue.empty()) {
        const int v = queue.front();
        queue.pop();
        for (int w : comp_adj[static_cast<std::size_t>(v)]) {
            comp_layer[static_cast<std::size_t>(w)] = std::max(
                comp_layer[static_cast<std::size_t>(w)],
                comp_layer[static_cast<std::size_t>(v)] + 1);
            if (--indeg[static_cast<std::size_t>(w)] == 0) queue.push(w);
        }
    }
    std::vector<int> node_layer(static_cast<std::size_t>(n), 0);
    std::map<int, std::vector<int>> raw_layers;
    for (int i = 0; i < n; ++i) {
        const int layer = comp_layer[static_cast<std::size_t>(scc.comp[static_cast<std::size_t>(i)])];
        node_layer[static_cast<std::size_t>(i)] = layer;
        raw_layers[layer].push_back(i);
    }

    const auto degree_of = [&](int id) {
        const FileNode& node = result_->nodes[static_cast<std::size_t>(id)];
        return node.incoming + node.outgoing;
    };
    auto sort_ids_by_degree = [&](std::vector<int>& ids) {
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const int da = degree_of(a);
            const int db = degree_of(b);
            if (da != db) return da > db;
            const std::string ra = result_->nodes[static_cast<std::size_t>(a)].rel_path;
            const std::string rb = result_->nodes[static_cast<std::size_t>(b)].rel_path;
            return ra < rb;
        });
    };
    std::vector<std::vector<int>> columns;
    std::vector<int> column_layer_numbers;
    columns.reserve(raw_layers.size());
    for (auto& [layer_number, ids] : raw_layers) {
        sort_ids_by_degree(ids);
        columns.push_back(ids);
        column_layer_numbers.push_back(layer_number);
    }

    // 2. 同列按邻层 barycenter 多轮排序减少交叉
    std::unordered_map<int, double> position;
    auto update_column_positions = [&](const std::vector<int>& ids) {
        const double denom = ids.size() > 1 ? static_cast<double>(ids.size() - 1) : 1.0;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            position[ids[i]] = ids.size() > 1 ? static_cast<double>(i) / denom : 0.5;
        }
    };
    for (const auto& ids : columns) update_column_positions(ids);
    auto sort_column_barycenter = [&](int column_index) {
        std::vector<int>& ids = columns[static_cast<std::size_t>(column_index)];
        if (ids.size() <= 1) return;
        const int layer = column_layer_numbers[static_cast<std::size_t>(column_index)];
        std::vector<std::pair<double, int>> scored;
        scored.reserve(ids.size());
        for (int id : ids) {
            double sum = 0.0;
            int weight = 0;
            for (int other : neighbors[static_cast<std::size_t>(id)]) {
                if (node_layer[static_cast<std::size_t>(other)] == layer) continue;
                const auto it = position.find(other);
                if (it == position.end()) continue;
                sum += it->second;
                ++weight;
            }
            const double score = weight > 0 ? sum / static_cast<double>(weight)
                                             : position[id];
            scored.push_back({score, id});
        }
        std::sort(scored.begin(), scored.end(), [&](const auto& a, const auto& b) {
            if (std::fabs(a.first - b.first) > 1.0e-6) return a.first < b.first;
            const int da = degree_of(a.second);
            const int db = degree_of(b.second);
            if (da != db) return da > db;
            return result_->nodes[static_cast<std::size_t>(a.second)].rel_path
                < result_->nodes[static_cast<std::size_t>(b.second)].rel_path;
        });
        for (std::size_t i = 0; i < ids.size(); ++i) ids[i] = scored[i].second;
        update_column_positions(ids);
    };
    for (int sweep = 0; sweep < 3; ++sweep) {
        if ((sweep & 1) == 0) {
            for (int c = 0; c < static_cast<int>(columns.size()); ++c) sort_column_barycenter(c);
        } else {
            for (int c = static_cast<int>(columns.size()) - 1; c >= 0; --c) sort_column_barycenter(c);
        }
    }

    // 3. 列布局
    const float cell_h = 24.0f;
    const float gap_y = 5.0f;
    const float col_spacing = 340.0f;
    for (int c = 0; c < static_cast<int>(columns.size()); ++c) {
        const std::vector<int>& ids = columns[static_cast<std::size_t>(c)];
        const int count = static_cast<int>(ids.size());
        const float total = static_cast<float>(count) * cell_h
            + static_cast<float>(std::max(0, count - 1)) * gap_y;
        float y = -total * 0.5f;
        const float col_x = static_cast<float>(c) * col_spacing;
        float max_width = 190.0f;
        for (int id : ids) {
            const FileNode& node = result_->nodes[static_cast<std::size_t>(id)];
            const float degree = static_cast<float>(node.incoming + node.outgoing);
            const float w = std::clamp(150.0f + 7.0f * std::sqrt(degree), 150.0f, 220.0f);
            Item item;
            item.file_id = id;
            item.cluster_key = cluster_key_for(node.rel_path);
            item.label = basename_of(node.rel_path);
            item.full_label = node.rel_path;
            item.header = node.kind == NodeKind::Header;
            item.unused = node.semantic_unused;
            item.cycle = node.in_cycle;
            item.incoming_edges = node.incoming;
            item.outgoing_edges = node.outgoing;
            item.rect = {{col_x - w * 0.5f, y}, {w, cell_h}};
            file_to_item_[id] = static_cast<int>(items_.size());
            items_.push_back(std::move(item));
            max_width = std::max(max_width, w);
            y += cell_h + gap_y;
        }
        ColumnBand band;
        band.label = "layer " + std::to_string(column_layer_numbers[static_cast<std::size_t>(c)]);
        const float band_w = max_width + 48.0f;
        band.rect = {{col_x - band_w * 0.5f, -total * 0.5f - 30.0f},
                     {band_w, total + 42.0f}};
        column_bands_.push_back(std::move(band));
    }

    // 4. 边
    if (aggregate_edges_) {
        struct FileLayerAgg
        {
            int count = 0;
            int unused = 0;
            int include_index = -1;
        };
        std::map<std::pair<int, int>, FileLayerAgg> agg;
        for (const ProjectEdge& pe : project_edges) {
            const auto a = file_to_item_.find(pe.from);
            const auto b = file_to_item_.find(pe.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(pe.index)];
            FileLayerAgg& item = agg[{a->second, b->second}];
            if (item.count == 0) item.include_index = pe.index;
            item.count++;
            if (edge.semantic_unused) item.unused++;
        }
        for (const auto& [pair, item] : agg) {
            DrawEdge de;
            de.from = pair.first;
            de.to = pair.second;
            de.count = item.count;
            de.unused = item.unused;
            de.include_index = item.count == 1 ? item.include_index : -1;
            edges_.push_back(de);
        }
    } else {
        for (const ProjectEdge& pe : project_edges) {
            const auto a = file_to_item_.find(pe.from);
            const auto b = file_to_item_.find(pe.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(pe.index)];
            DrawEdge de;
            de.from = a->second;
            de.to = b->second;
            de.count = 1;
            de.unused = edge.semantic_unused ? 1 : 0;
            de.include_index = pe.index;
            edges_.push_back(de);
        }
    }
}

void GraphCanvas::rebuild_focus_layout()
{
    if (result_ == nullptr || selected_file_ < 0
        || selected_file_ >= static_cast<int>(result_->nodes.size())) {
        return;
    }
    const int n = static_cast<int>(result_->nodes.size());
    const int center_id = selected_file_;
    std::vector<std::vector<int>> out(static_cast<std::size_t>(n));
    std::vector<std::vector<int>> in(static_cast<std::size_t>(n));
    for (const IncludeEdge& edge : result_->edges) {
        if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0
            || edge.from >= n || edge.to >= n || edge.from == edge.to) {
            continue;
        }
        out[static_cast<std::size_t>(edge.from)].push_back(edge.to);
        in[static_cast<std::size_t>(edge.to)].push_back(edge.from);
    }
    auto sort_unique = [&](std::vector<int>& ids) {
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            return result_->nodes[static_cast<std::size_t>(a)].rel_path
                < result_->nodes[static_cast<std::size_t>(b)].rel_path;
        });
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    };
    for (auto& ids : out) sort_unique(ids);
    for (auto& ids : in) sort_unique(ids);

    std::vector<char> included(static_cast<std::size_t>(n), 0);
    std::vector<char> is_out1(static_cast<std::size_t>(n), 0);
    std::vector<char> is_in1(static_cast<std::size_t>(n), 0);
    std::vector<char> is_out2(static_cast<std::size_t>(n), 0);
    std::vector<char> is_in2(static_cast<std::size_t>(n), 0);
    std::vector<char> is_mixed(static_cast<std::size_t>(n), 0);
    included[static_cast<std::size_t>(center_id)] = 1;

    std::vector<int> direct_out;
    for (int id : out[static_cast<std::size_t>(center_id)]) {
        if (included[static_cast<std::size_t>(id)]) continue;
        included[static_cast<std::size_t>(id)] = 1;
        is_out1[static_cast<std::size_t>(id)] = 1;
        direct_out.push_back(id);
    }
    std::vector<int> direct_in;
    for (int id : in[static_cast<std::size_t>(center_id)]) {
        if (included[static_cast<std::size_t>(id)]) continue;
        included[static_cast<std::size_t>(id)] = 1;
        is_in1[static_cast<std::size_t>(id)] = 1;
        direct_in.push_back(id);
    }
    auto degree_of = [&](int id) {
        const FileNode& node = result_->nodes[static_cast<std::size_t>(id)];
        return node.incoming + node.outgoing;
    };
    auto sort_direct = [&](std::vector<int>& ids) {
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const std::string ca = cluster_key_for(result_->nodes[static_cast<std::size_t>(a)].rel_path);
            const std::string cb = cluster_key_for(result_->nodes[static_cast<std::size_t>(b)].rel_path);
            if (ca != cb) return ca < cb;
            const int da = degree_of(a);
            const int db = degree_of(b);
            if (da != db) return da > db;
            return result_->nodes[static_cast<std::size_t>(a)].rel_path
                < result_->nodes[static_cast<std::size_t>(b)].rel_path;
        });
    };
    sort_direct(direct_out);
    sort_direct(direct_in);

    std::vector<int> out2;
    for (int id : direct_out) {
        for (int next : out[static_cast<std::size_t>(id)]) {
            if (included[static_cast<std::size_t>(next)]) continue;
            included[static_cast<std::size_t>(next)] = 1;
            is_out2[static_cast<std::size_t>(next)] = 1;
            out2.push_back(next);
        }
    }
    std::vector<int> in2;
    for (int id : direct_in) {
        for (int next : in[static_cast<std::size_t>(id)]) {
            if (included[static_cast<std::size_t>(next)]) continue;
            included[static_cast<std::size_t>(next)] = 1;
            is_in2[static_cast<std::size_t>(next)] = 1;
            in2.push_back(next);
        }
    }
    std::vector<int> mixed;
    for (int id : direct_out) {
        for (int next : in[static_cast<std::size_t>(id)]) {
            if (included[static_cast<std::size_t>(next)]) continue;
            included[static_cast<std::size_t>(next)] = 1;
            is_mixed[static_cast<std::size_t>(next)] = 1;
            mixed.push_back(next);
        }
    }
    for (int id : direct_in) {
        for (int next : out[static_cast<std::size_t>(id)]) {
            if (included[static_cast<std::size_t>(next)]) continue;
            included[static_cast<std::size_t>(next)] = 1;
            is_mixed[static_cast<std::size_t>(next)] = 1;
            mixed.push_back(next);
        }
    }
    auto sort_barycenter = [&](std::vector<int>& ids, const std::vector<int>& parents,
                               bool id_before_parent) {
        std::unordered_map<int, double> parent_pos;
        const double denom = parents.size() > 1 ? static_cast<double>(parents.size() - 1) : 1.0;
        for (std::size_t i = 0; i < parents.size(); ++i) {
            parent_pos[parents[i]] = parents.size() > 1 ? static_cast<double>(i) / denom : 0.5;
        }
        auto score_of = [&](int id) {
            double sum = 0.0;
            int weight = 0;
            for (std::size_t i = 0; i < parents.size(); ++i) {
                const int parent = parents[i];
                const bool linked = id_before_parent
                    ? contains_sorted(out[static_cast<std::size_t>(id)], parent)
                    : contains_sorted(out[static_cast<std::size_t>(parent)], id);
                if (!linked) continue;
                sum += parent_pos[parent];
                ++weight;
            }
            return weight > 0 ? sum / static_cast<double>(weight) : 0.5;
        };
        std::vector<std::pair<double, int>> scored;
        scored.reserve(ids.size());
        for (int id : ids) scored.push_back({score_of(id), id});
        std::sort(scored.begin(), scored.end(), [&](const auto& a, const auto& b) {
            if (std::fabs(a.first - b.first) > 1.0e-6) return a.first < b.first;
            const int da = degree_of(a.second);
            const int db = degree_of(b.second);
            if (da != db) return da > db;
            return result_->nodes[static_cast<std::size_t>(a.second)].rel_path
                < result_->nodes[static_cast<std::size_t>(b.second)].rel_path;
        });
        for (std::size_t i = 0; i < ids.size(); ++i) ids[i] = scored[i].second;
    };
    sort_barycenter(out2, direct_out, false);
    sort_barycenter(in2, direct_in, true);
    std::sort(mixed.begin(), mixed.end(), [&](int a, int b) {
        const std::string ca = cluster_key_for(result_->nodes[static_cast<std::size_t>(a)].rel_path);
        const std::string cb = cluster_key_for(result_->nodes[static_cast<std::size_t>(b)].rel_path);
        if (ca != cb) return ca < cb;
        const int da = degree_of(a);
        const int db = degree_of(b);
        if (da != db) return da > db;
        return result_->nodes[static_cast<std::size_t>(a)].rel_path
            < result_->nodes[static_cast<std::size_t>(b)].rel_path;
    });

    std::vector<int> ordered;
    ordered.push_back(center_id);
    ordered.insert(ordered.end(), direct_out.begin(), direct_out.end());
    ordered.insert(ordered.end(), direct_in.begin(), direct_in.end());
    ordered.insert(ordered.end(), out2.begin(), out2.end());
    ordered.insert(ordered.end(), in2.begin(), in2.end());
    ordered.insert(ordered.end(), mixed.begin(), mixed.end());
    const int kMaxFocusNodes = 64;
    const int omitted = static_cast<int>(ordered.size()) > kMaxFocusNodes
        ? static_cast<int>(ordered.size()) - kMaxFocusNodes : 0;
    if (omitted > 0) ordered.resize(static_cast<std::size_t>(kMaxFocusNodes));

    std::vector<int> col_out1, col_in1, col_out2, col_in2, col_mixed;
    for (int id : ordered) {
        if (id == center_id) continue;
        if (is_out1[static_cast<std::size_t>(id)]) col_out1.push_back(id);
        else if (is_in1[static_cast<std::size_t>(id)]) col_in1.push_back(id);
        else if (is_out2[static_cast<std::size_t>(id)]) col_out2.push_back(id);
        else if (is_in2[static_cast<std::size_t>(id)]) col_in2.push_back(id);
        else if (is_mixed[static_cast<std::size_t>(id)]) col_mixed.push_back(id);
    }

    auto make_item = [&](int id) {
        const FileNode& node = result_->nodes[static_cast<std::size_t>(id)];
        Item item;
        item.file_id = id;
        item.cluster_key = cluster_key_for(node.rel_path);
        item.label = basename_of(node.rel_path);
        item.full_label = node.rel_path;
        item.header = node.kind == NodeKind::Header;
        item.unused = node.semantic_unused;
        item.cycle = node.in_cycle;
        item.incoming_edges = node.incoming;
        item.outgoing_edges = node.outgoing;
        return item;
    };
    auto add_item = [&](Item item) {
        file_to_item_[item.file_id] = static_cast<int>(items_.size());
        items_.push_back(std::move(item));
    };

    Item center_item = make_item(center_id);
    center_item.rect = {{-110.0f, -15.0f}, {220.0f, 30.0f}};
    add_item(std::move(center_item));

    const float cell_w = 172.0f;
    const float cell_h = 23.0f;
    const float gap_y = 6.0f;
    float lowest = 15.0f;
    auto place_column = [&](const std::vector<int>& ids, float center_x) {
        if (ids.empty()) return;
        const int count = static_cast<int>(ids.size());
        const float total = static_cast<float>(count) * cell_h
            + static_cast<float>(count - 1) * gap_y;
        float y = -total * 0.5f;
        for (int id : ids) {
            Item item = make_item(id);
            const float degree = static_cast<float>(item.incoming_edges + item.outgoing_edges);
            const float w = std::clamp(146.0f + 6.0f * std::sqrt(degree), 146.0f, 188.0f);
            item.rect = {{center_x - w * 0.5f, y}, {w, cell_h}};
            add_item(std::move(item));
            y += cell_h + gap_y;
        }
        lowest = std::max(lowest, total * 0.5f);
    };
    place_column(col_in2, -540.0f);
    place_column(col_in1, -280.0f);
    place_column(col_out1, 280.0f);
    place_column(col_out2, 540.0f);

    if (!col_mixed.empty()) {
        const float row_y = lowest + 54.0f;
        const int cols = std::min(4, static_cast<int>(col_mixed.size()));
        const int rows = (static_cast<int>(col_mixed.size()) + cols - 1) / cols;
        const float gap_x = 12.0f;
        const float row_total = static_cast<float>(cols) * cell_w
            + static_cast<float>(cols - 1) * gap_x;
        for (int i = 0; i < static_cast<int>(col_mixed.size()); ++i) {
            const int col = i % cols;
            const int row = i / cols;
            Item item = make_item(col_mixed[static_cast<std::size_t>(i)]);
            item.rect = {{-row_total * 0.5f + static_cast<float>(col) * (cell_w + gap_x),
                          row_y + static_cast<float>(row) * (cell_h + gap_y)},
                         {cell_w, cell_h}};
            add_item(std::move(item));
        }
        lowest = row_y + static_cast<float>(rows) * (cell_h + gap_y) - gap_y;
    }
    if (omitted > 0) {
        Item other;
        other.file_id = -1;
        other.cluster_key.clear();
        other.label = "其余 " + std::to_string(omitted) + " 个";
        other.full_label = "未展开 " + std::to_string(omitted) + " 个节点";
        other.aggregate = true;
        other.rect = {{-110.0f, lowest + 42.0f}, {220.0f, 28.0f}};
        items_.push_back(std::move(other));
    }

    if (aggregate_edges_) {
        struct FocusAgg
        {
            int count = 0;
            int unused = 0;
            int include_index = -1;
        };
        std::map<std::pair<int, int>, FocusAgg> agg;
        for (int i = 0; i < static_cast<int>(result_->edges.size()); ++i) {
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(i)];
            if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
            const auto a = file_to_item_.find(edge.from);
            const auto b = file_to_item_.find(edge.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            FocusAgg& item = agg[{a->second, b->second}];
            if (item.count == 0) item.include_index = i;
            item.count++;
            if (edge.semantic_unused) item.unused++;
        }
        for (const auto& [pair, item] : agg) {
            DrawEdge de;
            de.from = pair.first;
            de.to = pair.second;
            de.count = item.count;
            de.unused = item.unused;
            de.include_index = item.count == 1 ? item.include_index : -1;
            edges_.push_back(de);
        }
    } else {
        for (int i = 0; i < static_cast<int>(result_->edges.size()); ++i) {
            const IncludeEdge& edge = result_->edges[static_cast<std::size_t>(i)];
            if (edge.status != EdgeStatus::Project || edge.from < 0 || edge.to < 0) continue;
            const auto a = file_to_item_.find(edge.from);
            const auto b = file_to_item_.find(edge.to);
            if (a == file_to_item_.end() || b == file_to_item_.end()) continue;
            if (a->second == b->second) continue;
            DrawEdge de;
            de.from = a->second;
            de.to = b->second;
            de.count = 1;
            de.unused = edge.semantic_unused ? 1 : 0;
            de.include_index = i;
            edges_.push_back(de);
        }
    }

    world_min_ = {0.0f, 0.0f};
    world_max_ = {0.0f, 0.0f};
    for (const Item& item : items_) {
        world_min_.x = std::min(world_min_.x, item.rect.pos.x);
        world_min_.y = std::min(world_min_.y, item.rect.pos.y);
        world_max_.x = std::max(world_max_.x, item.rect.pos.x + item.rect.size.x);
        world_max_.y = std::max(world_max_.y, item.rect.pos.y + item.rect.size.y);
    }
    focus_center_world_ = {0.0f, 0.0f};
    focus_center_valid_ = true;
}

void GraphCanvas::reset_fit()
{
    fit_pending_ = true;
}

glm::vec2 GraphCanvas::measure(glm::vec2 constraints)
{
    const float w = std::isfinite(constraints.x) && constraints.x > 0.0f ? constraints.x : 800.0f;
    const float h = std::isfinite(constraints.y) && constraints.y > 0.0f ? constraints.y : 560.0f;
    return clamp_size({w, h});
}

void GraphCanvas::arrange(xel::ui::Rect slot)
{
    set_geometry(slot);
    if (needs_layout_) rebuild_layout();
    if (fit_pending_ && bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
}

void GraphCanvas::fit()
{
    if (items_.empty()) {
        zoom_ = 1.0f;
        pan_ = {0.0f, 0.0f};
        fit_pending_ = false;
        return;
    }
    const float margin = 28.0f;
    const float avail_w = std::max(1.0f, bounds_.size.x - margin * 2.0f);
    const float avail_h = std::max(1.0f, bounds_.size.y - margin * 2.0f);
    if (mode_ == LayoutMode::Focus && focus_center_valid_) {
        const float half_x = std::max(1.0f, std::max(std::fabs(world_min_.x - focus_center_world_.x),
                                                     std::fabs(world_max_.x - focus_center_world_.x)));
        const float half_y = std::max(1.0f, std::max(std::fabs(world_min_.y - focus_center_world_.y),
                                                     std::fabs(world_max_.y - focus_center_world_.y)));
        zoom_ = std::min(avail_w / (half_x * 2.0f), avail_h / (half_y * 2.0f));
        zoom_ = std::clamp(zoom_, 0.06f, 2.5f);
        pan_ = bounds_.size * 0.5f - focus_center_world_ * zoom_;
        fit_pending_ = false;
        return;
    }
    const glm::vec2 span = world_max_ - world_min_;
    zoom_ = std::min(avail_w / std::max(1.0f, span.x), avail_h / std::max(1.0f, span.y));
    zoom_ = std::clamp(zoom_, 0.06f, 2.5f);
    const glm::vec2 world_center = (world_min_ + world_max_) * 0.5f;
    pan_ = bounds_.size * 0.5f - world_center * zoom_;
    fit_pending_ = false;
}

glm::vec2 GraphCanvas::world_to_view(glm::vec2 world) const
{
    return bounds_.pos + world * zoom_ + pan_;
}

glm::vec2 GraphCanvas::view_to_world(glm::vec2 view) const
{
    return (view - bounds_.pos - pan_) / std::max(0.001f, zoom_);
}

xel::ui::Rect GraphCanvas::world_rect_to_view(const xel::ui::Rect& rect) const
{
    const glm::vec2 p = world_to_view(rect.pos);
    return {p, rect.size * zoom_};
}

void GraphCanvas::apply_zoom_at(glm::vec2 view_pos, float factor)
{
    const glm::vec2 anchor_world = view_to_world(view_pos);
    const float next_zoom = std::clamp(zoom_ * factor, 0.06f, 5.0f);
    if (std::fabs(next_zoom - zoom_) < 1.0e-5f) return;
    zoom_ = next_zoom;
    const glm::vec2 current_screen = world_to_view(anchor_world);
    pan_ += view_pos - current_screen;
    fit_pending_ = false;
}

void GraphCanvas::focus_file(int file_id)
{
    selected_file_ = file_id;
    selected_cluster_.clear();
    clear_edge_selection();
    if (mode_ == LayoutMode::Focus) {
        needs_layout_ = true;
        fit_pending_ = true;
        rebuild_layout();
        if (bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) fit();
        return;
    }
    const auto it = file_to_item_.find(file_id);
    if (it == file_to_item_.end() || it->second < 0
        || it->second >= static_cast<int>(items_.size())) {
        return;
    }
    const Item& item = items_[static_cast<std::size_t>(it->second)];
    const glm::vec2 world_center = item.rect.pos + item.rect.size * 0.5f;
    zoom_ = std::max(zoom_, 1.0f);
    pan_ = bounds_.size * 0.5f - world_center * zoom_;
    fit_pending_ = false;
}

bool GraphCanvas::point_in_world_item(glm::vec2 world, int& index) const
{
    for (int i = static_cast<int>(items_.size()) - 1; i >= 0; --i) {
        if (items_[static_cast<std::size_t>(i)].rect.contains(world)) {
            index = i;
            return true;
        }
    }
    return false;
}

int GraphCanvas::item_file_id(int index) const
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return -1;
    return items_[static_cast<std::size_t>(index)].file_id;
}

glm::vec2 GraphCanvas::item_center_view(int index) const
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return {0.0f, 0.0f};
    return world_to_view(rect_center(items_[static_cast<std::size_t>(index)].rect));
}

int GraphCanvas::hit_item_at(glm::vec2 view_pos) const
{
    if (!bounds_.contains(view_pos)) return -1;
    int index = -1;
    return point_in_world_item(view_to_world(view_pos), index) ? index : -1;
}

int GraphCanvas::hit_edge_at(glm::vec2 view_pos) const
{
    if (!bounds_.contains(view_pos)) return -1;
    int index = -1;
    return point_on_world_edge(view_to_world(view_pos), index) ? index : -1;
}

bool GraphCanvas::point_on_world_edge(glm::vec2 world, int& index) const
{
    const int sel = selected_item_index();
    const float threshold = 6.0f / std::max(0.06f, zoom_);
    float best = threshold;
    int best_index = -1;
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        const DrawEdge& edge = edges_[static_cast<std::size_t>(i)];
        if (!edge_is_drawable(edge, sel, hovered_item_)) continue;
        const EdgePath path = edge_path(i);
        if (path.count < 2) continue;
        float edge_best = threshold;
        for (int k = 0; k + 1 < path.count; ++k) {
            const float dist = distance_to_segment(world,
                path.points[static_cast<std::size_t>(k)],
                path.points[static_cast<std::size_t>(k + 1)]);
            edge_best = std::min(edge_best, dist);
        }
        if (edge_best <= best) {
            best = edge_best;
            best_index = i;
        }
    }
    index = best_index;
    return best_index >= 0;
}

void GraphCanvas::draw_text(xel::ui::PaintContext& ctx, glm::vec2 pos, float size,
                            const std::string& text, glm::vec4 color,
                            const xel::ui::Rect& clip) const
{
    if (ctx.atlas == nullptr || text.empty()) return;
    const graphics::TextClip tc{clip.pos.x, clip.pos.y, clip.pos.x + clip.size.x,
                                clip.pos.y + clip.size.y};
    ctx.atlas->append_text(ctx.list, pos.x, pos.y, size, text, color, tc);
}

void GraphCanvas::paint(xel::ui::PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    const auto& theme = ctx.theme;
    const xel::ui::Rect view{bounds_.pos, bounds_.size};
    list.push_clip({view.pos.x, view.pos.y, view.size.x, view.size.y});
    graphics::draw_rect(list, {view.pos.x, view.pos.y, view.size.x, view.size.y},
                         ui::srgb_hex(0x11151B));

    if (result_ == nullptr || items_.empty()) {
        const glm::vec4 muted = theme.text_muted;
        const std::string message = result_ == nullptr
            ? "点击 Analyze 生成依赖图（默认排除 build* / _deps / external / assets / docs / scripts / examples / interpreter / tools）"
            : "Focus 视图需要先选中一个文件（在 File view 点击节点或右侧列表）";
        draw_text(ctx, view.pos + glm::vec2{20.0f, 20.0f}, 16.0f, message, muted, view);
        list.pop_clip();
        return;
    }

    const int selected_item = selected_item_index();

    std::vector<unsigned char> neighbor(items_.size(), 0);
    if (selected_item >= 0 && selected_item < static_cast<int>(items_.size())) {
        neighbor[static_cast<std::size_t>(selected_item)] = 1;
        for (const DrawEdge& edge : edges_) {
            if (edge.from == selected_item && edge.to >= 0 && edge.to < static_cast<int>(items_.size())) {
                neighbor[static_cast<std::size_t>(edge.to)] = 1;
            }
            if (edge.to == selected_item && edge.from >= 0 && edge.from < static_cast<int>(items_.size())) {
                neighbor[static_cast<std::size_t>(edge.from)] = 1;
            }
        }
    }

    // 边用暖色/洋红 与节点的蓝/绿/红/橙色块明显区分
    const glm::vec4 base_edge = with_alpha(ui::srgb_hex(0xAAB6C7), 0.30f);
    const glm::vec4 selected_edge = ui::srgb_hex(0xFFD166, 0.98f);
    const glm::vec4 chosen_edge = ui::srgb_hex(0xFFF2A8, 1.0f);
    const glm::vec4 unused_edge = ui::srgb_hex(0xFF5C8A, 0.96f);
    const glm::vec4 cluster_fill = ui::srgb_hex(0x1B222B, 0.92f);
    const glm::vec4 cluster_border = with_alpha(theme.panel_border, 0.85f);
    const glm::vec4 text_color = theme.text;
    const glm::vec4 muted = theme.text_muted;
    const glm::vec4 header_fill = ui::srgb_hex(0x2A4F70);
    const glm::vec4 source_fill = ui::srgb_hex(0x28543F);
    const glm::vec4 cluster_node_fill = ui::srgb_hex(0x334155);
    const glm::vec4 cycle_fill = ui::srgb_hex(0x703535);
    const glm::vec4 unused_fill = ui::srgb_hex(0x8A5425);
    const glm::vec4 unused_node_border = ui::srgb_hex(0xF0A050);
    const glm::vec4 accent = theme.accent;
    // LOD：缩小时只保留色块和边，放大后逐步显示更多细节
    const bool all_edges_visible = (mode_ != LayoutMode::Files
                                    && mode_ != LayoutMode::FileLayers) || show_all_edges_;
    const bool dense_edges = all_edges_visible
        && edges_.size() > static_cast<std::size_t>(kDenseEdgeThreshold);
    const bool hard_dense_edges = all_edges_visible
        && edges_.size() > static_cast<std::size_t>(kHardDenseEdgeThreshold);
    const bool lod_labels = show_labels_ && zoom_ >= 0.20f;
    const bool lod_file_labels = show_labels_ && zoom_ >= 0.42f;
    const bool lod_arrows = show_arrows_ && zoom_ >= 0.22f && !dense_edges;
    const bool lod_edge_counts = show_labels_ && zoom_ >= 0.38f && !dense_edges;
    const bool lod_badges = show_labels_ && zoom_ >= 0.45f;
    auto badge_reserve_width = [&](const Item& item) -> float {
        if (!lod_badges || item.aggregate) return 0.0f;
        float reserve = 0.0f;
        if (item.unused > 0) {
            const std::size_t digits = std::to_string(item.unused).size();
            reserve += std::max(18.0f, 10.0f + static_cast<float>(digits) * 6.0f) + 5.0f;
        }
        if (item.cycle) reserve += 12.0f;
        return reserve;
    };

    if (mode_ == LayoutMode::FileLayers) {
        for (const ColumnBand& band : column_bands_) {
            const xel::ui::Rect screen = world_rect_to_view(band.rect);
            const xel::ui::Rect clipped = screen.intersect(view);
            if (clipped.size.x <= 0.0f || clipped.size.y <= 0.0f) continue;
            graphics::draw_rounded_rect(list,
                                        {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                        6.0f, ui::srgb_hex(0x171E27, 0.74f));
            graphics::draw_frame(list,
                                 {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                 6.0f, 1.0f, with_alpha(theme.panel_border, 0.55f));
            if (lod_labels) {
                const float label_w = static_cast<float>(band.label.size()) * 7.2f;
                const float tx = screen.pos.x + std::max(8.0f, (screen.size.x - label_w) * 0.5f);
                draw_text(ctx, {tx, screen.pos.y + 5.0f}, 12.0f, band.label,
                          with_alpha(accent, 0.95f),
                          {{screen.pos.x + 2.0f, screen.pos.y},
                           {std::max(0.0f, screen.size.x - 4.0f), 22.0f}});
            }
        }
    }

    if (mode_ == LayoutMode::Layers) {
        for (const LayerBand& band : layer_bands_) {
            const xel::ui::Rect screen = world_rect_to_view(band.rect);
            const xel::ui::Rect clipped = screen.intersect(view);
            if (clipped.size.x <= 0.0f || clipped.size.y <= 0.0f) continue;
            graphics::draw_rounded_rect(list,
                                        {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                        5.0f, ui::srgb_hex(0x171E27, 0.78f));
            graphics::draw_frame(list,
                                 {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                 5.0f, 1.0f, with_alpha(theme.panel_border, 0.55f));
            if (lod_labels) {
                draw_text(ctx, screen.pos + glm::vec2{10.0f, 4.0f}, 12.0f, band.label,
                          with_alpha(accent, 0.95f),
                          {{screen.pos.x + 2.0f, screen.pos.y}, {std::max(0.0f, screen.size.x - 4.0f), 22.0f}});
            }
        }
    }

    if (mode_ == LayoutMode::Files) {
        for (const ClusterBox& box : cluster_boxes_) {
            const xel::ui::Rect screen = world_rect_to_view(box.rect);
            const xel::ui::Rect clipped = screen.intersect(view);
            if (clipped.size.x <= 0.0f || clipped.size.y <= 0.0f) continue;
            graphics::draw_rounded_rect(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                        6.0f, cluster_fill);
            graphics::draw_frame(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                 6.0f, 1.0f, cluster_border);
            if (lod_labels && screen.size.x > 80.0f) {
                std::string label = box.key + " [" + std::to_string(box.count) + "]"
                    + "  in " + std::to_string(box.incoming_edges)
                    + "  out " + std::to_string(box.outgoing_edges);
                if (box.unused > 0) label += "  unused " + std::to_string(box.unused);
                if (box.cycle) label += "  cycle";
                const xel::ui::Rect clip_rect{{screen.pos.x + 2.0f, screen.pos.y},
                                              {std::max(0.0f, screen.size.x - 26.0f), 24.0f}};
                draw_text(ctx, screen.pos + glm::vec2{8.0f, 4.0f}, 13.0f, label, accent, clip_rect);
                draw_text(ctx, screen.pos + glm::vec2{std::max(2.0f, screen.size.x - 20.0f), 4.0f},
                          13.0f, "[-]", with_alpha(muted, 0.95f),
                          {{screen.pos.x + screen.size.x - 24.0f, screen.pos.y}, {24.0f, 22.0f}});
            }
        }
    }

    auto arrowhead = [&](glm::vec2 from, glm::vec2 to, glm::vec4 color) {
        const glm::vec2 dir = to - from;
        const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (len < 4.0f) return;
        const glm::vec2 unit = dir / len;
        const glm::vec2 back = to - unit * 8.0f;
        const glm::vec2 normal{-unit.y, unit.x};
        const glm::vec2 wing = normal * 4.0f;
        graphics::draw_line(list, to, back + wing, color, 1.2f);
        graphics::draw_line(list, to, back - wing, color, 1.2f);
    };

    auto item_alpha = [&](int i, const Item& item) {
        float alpha = 1.0f;
        if (!search_.empty() && !item.matches_search) alpha = 0.20f;
        if (dim_unrelated_ && mode_ != LayoutMode::Focus && selected_item >= 0
            && !neighbor[static_cast<std::size_t>(i)] && selected_item != i) {
            alpha = std::min(alpha, 0.30f);
        }
        return alpha;
    };

    // 先画节点圆角矩形本体
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[static_cast<std::size_t>(i)];
        const xel::ui::Rect screen = world_rect_to_view(item.rect);
        const xel::ui::Rect clipped = screen.intersect(view);
        if (clipped.size.x <= 1.0f || clipped.size.y <= 1.0f) continue;
        const bool selected = i == selected_item;
        const bool hovered = i == hovered_item_;
        const float alpha = item_alpha(i, item);
        glm::vec4 fill = item.file_id < 0 ? cluster_node_fill
                                          : (item.header ? header_fill : source_fill);
        if (item.cycle) fill = cycle_fill;
        if (item.unused > 0) fill = unused_fill;
        // 选中只略微提亮并加白框 不替换主色 文字颜色保持不变
        if (selected) {
            fill = {std::min(1.0f, fill.r * 1.10f), std::min(1.0f, fill.g * 1.10f),
                    std::min(1.0f, fill.b * 1.10f), fill.a};
        } else if (hovered) {
            fill = {std::min(1.0f, fill.r * 1.18f), std::min(1.0f, fill.g * 1.18f),
                    std::min(1.0f, fill.b * 1.18f), fill.a};
        }
        fill.a = alpha;
        const float radius = std::min(4.0f, std::min(screen.size.x, screen.size.y) * 0.5f);
        graphics::draw_rounded_rect(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                    radius, fill);
        const float degree = static_cast<float>(item.incoming_edges + item.outgoing_edges);
        const float border_thickness = selected
            ? 2.2f
            : (hovered ? std::max(1.4f, std::clamp(1.0f + 0.12f * std::sqrt(degree), 1.0f, 1.9f))
                       : std::clamp(1.0f + 0.12f * std::sqrt(degree), 1.0f, 1.9f));
        const glm::vec4 border = selected ? with_alpha(ui::srgb_hex(0xFFFFFF), 1.0f)
                                         : with_alpha(item.unused > 0 ? unused_node_border : theme.panel_border,
                                                      selected ? 1.0f : 0.75f);
        graphics::draw_frame(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                             radius, border_thickness, with_alpha(border, alpha));
    }

    // 箭头线与边在节点圆角矩形之上
    // 按 base / highlight / selected 分组批量绘制，曲线采样后一次提交
    auto draw_edge_pass = [&](int edge_index, int pass) {
        if (edge_index < 0 || edge_index >= static_cast<int>(edges_.size())) return;
        const DrawEdge& edge = edges_[static_cast<std::size_t>(edge_index)];
        if (edge.from < 0 || edge.to < 0 || edge.from >= static_cast<int>(items_.size())
            || edge.to >= static_cast<int>(items_.size())) {
            return;
        }
        const bool chosen = edge_index == selected_edge_;
        if (pass == 2) {
            if (!chosen) return;
        } else if (chosen) {
            return;
        }
        if (!chosen && !edge_is_drawable(edge, selected_item, hovered_item_)) return;
        const Item& a = items_[static_cast<std::size_t>(edge.from)];
        const Item& b = items_[static_cast<std::size_t>(edge.to)];
        const bool search_dim = !search_.empty() && !(a.matches_search && b.matches_search);
        const bool related = selected_item >= 0
            && (edge.from == selected_item || edge.to == selected_item);
        const bool hovered_node_edge = hovered_item_ >= 0
            && (edge.from == hovered_item_ || edge.to == hovered_item_);
        const bool hovered_line = edge_index == hovered_edge_;
        const bool highlighted = related || hovered_node_edge || hovered_line;
        if (hard_dense_edges && !chosen && !highlighted) return;
        if (pass == 0 && (highlighted || edge.unused > 0)) return;
        if (pass == 1 && !highlighted && edge.unused <= 0) return;

        const EdgePath path = edge_path(edge_index);
        if (path.count < 2) return;
        glm::vec2 screen_pts[11];
        float min_x = 1.0e9f;
        float min_y = 1.0e9f;
        float max_x = -1.0e9f;
        float max_y = -1.0e9f;
        for (int k = 0; k < path.count; ++k) {
            const glm::vec2 p = world_to_view(path.points[static_cast<std::size_t>(k)]);
            screen_pts[k] = p;
            min_x = std::min(min_x, p.x);
            max_x = std::max(max_x, p.x);
            min_y = std::min(min_y, p.y);
            max_y = std::max(max_y, p.y);
        }
        if (max_x < view.left() || min_x > view.right()
            || max_y < view.top() || min_y > view.bottom()) {
            return;
        }
        glm::vec4 color = chosen_edge;
        float thickness = 2.4f;
        bool draw_arrow = true;
        if (pass == 0) {
            color = with_alpha(base_edge, show_all_edges_ ? 0.42f : 0.28f);
            if (search_dim) color.a *= 0.5f;
            thickness = 1.0f;
            draw_arrow = false;
        } else if (pass == 1) {
            if (edge.unused > 0) {
                color = with_alpha(unused_edge, highlighted ? 0.98f : 0.55f);
            } else if (related) {
                color = selected_edge;
            } else if (hovered_node_edge || hovered_line) {
                color = with_alpha(selected_edge, 0.78f);
            } else {
                color = with_alpha(base_edge, show_all_edges_ ? 0.42f : 0.28f);
            }
            if (search_dim && !highlighted) color.a *= 0.5f;
            thickness = related ? 1.8f : (highlighted ? 1.4f : 1.0f);
            draw_arrow = highlighted;
        }
        graphics::draw_polyline(list, screen_pts, static_cast<std::size_t>(path.count),
                                color, thickness);
        if (lod_arrows && draw_arrow) {
            const glm::vec4 arrow_color = pass == 2 ? chosen_edge : color;
            arrowhead(screen_pts[path.count - 2], screen_pts[path.count - 1], arrow_color);
        }
    };
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        if (i != selected_edge_) draw_edge_pass(i, 0);
    }
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        if (i != selected_edge_) draw_edge_pass(i, 1);
    }
    if (selected_edge_ >= 0) draw_edge_pass(selected_edge_, 2);

    // 聚合边数量标签在边之后统一绘制 避免打断几何批
    if (lod_edge_counts) {
        for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
            const DrawEdge& edge = edges_[static_cast<std::size_t>(i)];
            if (edge.count <= 1) continue;
            if (i != selected_edge_ && !edge_is_drawable(edge, selected_item, hovered_item_)) continue;
            const EdgePath path = edge_path(i);
            if (path.count < 2) continue;
            const glm::vec2 mid = world_to_view(path.points[static_cast<std::size_t>(path.count / 2)]);
            if (!view.contains(mid)) continue;
            const bool active = i == selected_edge_ || i == hovered_edge_
                || (selected_item >= 0 && (edge.from == selected_item || edge.to == selected_item))
                || (hovered_item_ >= 0 && (edge.from == hovered_item_ || edge.to == hovered_item_));
            const std::string count_label = "x" + std::to_string(edge.count);
            const xel::ui::Rect clip{{mid.x - 2.0f, mid.y - 16.0f}, {44.0f, 18.0f}};
            draw_text(ctx, {mid.x + 2.0f, mid.y - 16.0f}, 11.0f, count_label,
                      with_alpha(active ? selected_edge : accent, active ? 0.98f : 0.78f),
                      clip);
        }
    }

    // 标签最后画 保证文字不被边/箭头盖住
    if (lod_labels)
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[static_cast<std::size_t>(i)];
        if (item.file_id >= 0 && !lod_file_labels) continue;
        const xel::ui::Rect screen = world_rect_to_view(item.rect);
        const xel::ui::Rect clipped = screen.intersect(view);
        if (clipped.size.x <= 1.0f || clipped.size.y <= 1.0f) continue;
        if (!(screen.size.y >= 11.0f && screen.size.x >= 44.0f)) continue;
        const float alpha = item_alpha(i, item);
        const float reserve = badge_reserve_width(item);
        if (item.file_id < 0) {
            const std::string label = item.label;
            if (screen.size.y >= 44.0f) {
                const xel::ui::Rect clip1{{screen.pos.x + 2.0f, screen.pos.y},
                                          {std::max(0.0f, screen.size.x - 4.0f - reserve), 24.0f}};
                draw_text(ctx, screen.pos + glm::vec2{8.0f, 7.0f}, 13.0f, label,
                          with_alpha(text_color, alpha), clip1);
                std::string stats = std::format("in {}  out {}  unused {}",
                    item.incoming_edges, item.outgoing_edges, item.unused);
                if (item.cycle) stats += "  cycle";
                if (item.collapsed) stats += "  双击展开";
                const xel::ui::Rect clip2{{screen.pos.x + 2.0f, screen.pos.y + 26.0f},
                                          {std::max(0.0f, screen.size.x - 4.0f),
                                           std::max(0.0f, screen.size.y - 28.0f)}};
                draw_text(ctx, screen.pos + glm::vec2{8.0f, 28.0f}, 12.0f, stats,
                          with_alpha(muted, alpha), clip2);
            } else {
                const xel::ui::Rect clip1{{screen.pos.x + 2.0f, screen.pos.y},
                                          {std::max(0.0f, screen.size.x - 4.0f - reserve), screen.size.y}};
                draw_text(ctx, screen.pos + glm::vec2{8.0f, std::max(2.0f, (screen.size.y - 14.0f) * 0.5f)},
                          13.0f, label, with_alpha(text_color, alpha), clip1);
            }
        } else {
            const std::string label = item.label;
            const xel::ui::Rect clip_rect{{screen.pos.x + 2.0f, screen.pos.y},
                                          {std::max(0.0f, screen.size.x - 4.0f - reserve), screen.size.y}};
            draw_text(ctx, screen.pos + glm::vec2{7.0f, std::max(2.0f, (screen.size.y - 14.0f) * 0.5f)},
                      12.0f, label, with_alpha(text_color, alpha), clip_rect);
        }
    }

    // cycle 环 / unused 数量徽标：缩略时隐藏
    if (lod_badges) {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const Item& item = items_[static_cast<std::size_t>(i)];
            if (item.aggregate || (item.unused <= 0 && !item.cycle)) continue;
            const xel::ui::Rect screen = world_rect_to_view(item.rect);
            if (screen.intersect(view).size.x <= 1.0f || screen.size.x < 24.0f
                || screen.size.y < 12.0f) {
                continue;
            }
            const float alpha = item_alpha(i, item);
            const float y = screen.pos.y + std::max(1.0f, (screen.size.y - 15.0f) * 0.5f);
            float right = screen.pos.x + screen.size.x - 4.0f;
            if (item.unused > 0) {
                const std::string count = std::to_string(item.unused);
                const float bw = std::max(18.0f, 10.0f + static_cast<float>(count.size()) * 6.0f);
                const float bx = right - bw;
                if (bx > screen.pos.x + 2.0f) {
                    graphics::draw_rounded_rect(list, {bx, y, bw, 15.0f}, 4.0f,
                                                with_alpha(ui::srgb_hex(0xE07B22), alpha));
                    graphics::draw_frame(list, {bx, y, bw, 15.0f}, 4.0f, 1.0f,
                                         with_alpha(ui::srgb_hex(0x4D2B0C), alpha));
                    right = bx - 5.0f;
                }
            }
            if (item.cycle) {
                const float cx = right - 5.0f;
                if (cx - 6.0f > screen.pos.x + 2.0f) {
                    const float cy = screen.pos.y + screen.size.y * 0.5f;
                    graphics::draw_ring(list, {cx, cy}, 4.4f,
                                        with_alpha(ui::srgb_hex(0xFF7A7A), alpha), 1.6f);
                }
            }
        }
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const Item& item = items_[static_cast<std::size_t>(i)];
            if (item.aggregate || item.unused <= 0) continue;
            const xel::ui::Rect screen = world_rect_to_view(item.rect);
            if (screen.intersect(view).size.x <= 1.0f || screen.size.x < 24.0f
                || screen.size.y < 12.0f) {
                continue;
            }
            const std::string count = std::to_string(item.unused);
            const float bw = std::max(18.0f, 10.0f + static_cast<float>(count.size()) * 6.0f);
            const float bx = screen.pos.x + screen.size.x - 4.0f - bw;
            if (bx <= screen.pos.x + 2.0f) continue;
            const float y = screen.pos.y + std::max(1.0f, (screen.size.y - 15.0f) * 0.5f);
            const float tx = bx + (bw - static_cast<float>(count.size()) * 6.0f) * 0.5f;
            const xel::ui::Rect clip{{bx, y}, {bw, 15.0f}};
            draw_text(ctx, {tx, y + 2.0f}, 10.0f, count,
                      with_alpha(ui::srgb_hex(0xFFFFFF), item_alpha(i, item)), clip);
        }
    }

    // 统一颜色图例
    if (view.size.x >= 300.0f && view.size.y >= 180.0f) {
        struct LegendEntry
        {
            const char* label;
            glm::vec4 color;
        };
        const LegendEntry entries[] = {
            {"header", header_fill}, {"source", source_fill}, {"cluster", cluster_node_fill},
            {"cycle", cycle_fill}, {"unused", unused_fill},
        };
        const float swatch = 9.0f;
        const float gap = 11.0f;
        const float pad_x = 8.0f;
        float total = pad_x * 2.0f;
        for (const LegendEntry& entry : entries) {
            total += swatch + 4.0f + static_cast<float>(std::strlen(entry.label)) * 6.2f + gap;
        }
        total -= gap;
        const xel::ui::Rect legend{{view.pos.x + 12.0f, view.pos.y + view.size.y - 54.0f},
                                   {total, 20.0f}};
        graphics::draw_rounded_rect(list, {legend.pos.x, legend.pos.y, legend.size.x, legend.size.y},
                                    5.0f, ui::srgb_hex(0x1B222B, 0.94f));
        graphics::draw_frame(list, {legend.pos.x, legend.pos.y, legend.size.x, legend.size.y},
                             5.0f, 1.0f, with_alpha(theme.panel_border, 0.85f));
        float x = legend.pos.x + pad_x;
        const float cy = legend.pos.y + legend.size.y * 0.5f;
        for (const LegendEntry& entry : entries) {
            graphics::draw_rounded_rect(list, {x, cy - swatch * 0.5f, swatch, swatch}, 2.0f,
                                        with_alpha(entry.color, 0.95f));
            draw_text(ctx, {x + swatch + 4.0f, legend.pos.y + 4.0f}, 11.0f, entry.label,
                      with_alpha(muted, 0.95f), legend);
            x += swatch + 4.0f + static_cast<float>(std::strlen(entry.label)) * 6.2f + gap;
        }
    }

    // Focus 列标题
    if (mode_ == LayoutMode::Focus && lod_labels && items_.size() > 1) {
        const float col_x[] = {-540.0f, -280.0f, 0.0f, 280.0f, 540.0f};
        const char* titles[] = {"2-hop in", "incoming", "selected", "outgoing", "2-hop out"};
        float title_y = world_to_view({0.0f, world_min_.y}).y - 18.0f;
        title_y = std::max(view.top() + 36.0f, title_y);
        for (int i = 0; i < 5; ++i) {
            const glm::vec2 c = world_to_view({col_x[i], 0.0f});
            const std::string title = titles[i];
            const float w = static_cast<float>(title.size()) * 6.2f;
            const float x = c.x - w * 0.5f;
            if (x + w < view.left() || x > view.right()) continue;
            const xel::ui::Rect clip{{std::max(view.left(), x - 2.0f), title_y - 2.0f},
                                     {w + 4.0f, 18.0f}};
            draw_text(ctx, {x, title_y}, 11.0f, title,
                      with_alpha(i == 2 ? accent : muted, 0.95f), clip);
        }
    }

    // 右下角 minimap 与视口总览框
    {
        const xel::ui::Rect mini = minimap_rect();
        if (mini.size.x > 1.0f && mini.size.y > 1.0f) {
            graphics::draw_rounded_rect(list, {mini.pos.x, mini.pos.y, mini.size.x, mini.size.y},
                                        5.0f, ui::srgb_hex(0x1B222B, 0.94f));
            graphics::draw_frame(list, {mini.pos.x, mini.pos.y, mini.size.x, mini.size.y},
                                 5.0f, 1.0f, with_alpha(theme.panel_border, 0.85f));
            list.push_clip({mini.pos.x, mini.pos.y, mini.size.x, mini.size.y});
            float mscale = 1.0f;
            glm::vec2 moff{0.0f, 0.0f};
            minimap_transform(mscale, moff);
            for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
                const Item& item = items_[static_cast<std::size_t>(i)];
                const glm::vec2 p = item.rect.pos * mscale + moff;
                const glm::vec2 s = glm::max(item.rect.size * mscale, glm::vec2{1.5f, 1.5f});
                if (p.x + s.x < mini.pos.x || p.y + s.y < mini.pos.y
                    || p.x > mini.pos.x + mini.size.x || p.y > mini.pos.y + mini.size.y) {
                    continue;
                }
                glm::vec4 fill = item.file_id < 0 ? cluster_node_fill
                                                  : (item.header ? header_fill : source_fill);
                if (item.cycle) fill = cycle_fill;
                if (item.unused > 0) fill = unused_fill;
                if (i == selected_item) fill = ui::srgb_hex(0xFFFFFF);
                fill.a = 0.86f;
                graphics::draw_rect(list, {p.x, p.y, s.x, s.y}, fill);
            }
            const glm::vec2 w0 = view_to_world(view.pos);
            const glm::vec2 w1 = view_to_world(view.pos + view.size);
            const glm::vec2 m0 = w0 * mscale + moff;
            const glm::vec2 m1 = w1 * mscale + moff;
            const glm::vec2 vp_lo = glm::min(m0, m1);
            const glm::vec2 vp_size = glm::max(glm::vec2{2.0f, 2.0f}, glm::abs(m1 - m0));
            graphics::draw_frame(list, {vp_lo.x, vp_lo.y, vp_size.x, vp_size.y}, 0.0f, 1.0f,
                                 with_alpha(accent, 0.95f));
            list.pop_clip();
        }
    }

    // 悬停 tooltip
    if (hovered_item_ >= 0 && hovered_item_ < static_cast<int>(items_.size())
        && view.contains(hover_pos_)) {
        const Item& item = items_[static_cast<std::size_t>(hovered_item_)];
        std::string tip = item.full_label;
        if (item.file_id >= 0 && result_ != nullptr && item.file_id < static_cast<int>(result_->nodes.size())) {
            const FileNode& node = result_->nodes[static_cast<std::size_t>(item.file_id)];
            tip += std::format("\nkind {}  in {}  out {}  cycle {}  unused {}",
                               node.kind == NodeKind::Header ? "header" : "source",
                               node.incoming, node.outgoing, node.in_cycle ? "yes" : "no",
                               node.semantic_unused);
        } else if (item.aggregate) {
            tip += "\n点击边可查看详情 · 缩小外围或使用搜索定位";
        } else {
            tip += std::format("\ncluster  files {}  in {}  out {}  unused {}  cycle {}",
                               item.file_count, item.incoming_edges, item.outgoing_edges,
                               item.unused, item.cycle ? "yes" : "no");
            if (item.collapsed) tip += "\n双击展开 cluster";
            else if (mode_ == LayoutMode::Files) tip += "\n双击标题折叠 cluster";
        }
        const float tip_w = 430.0f;
        const float tip_h = 52.0f;
        glm::vec2 tip_pos = hover_pos_ + glm::vec2{14.0f, 16.0f};
        if (tip_pos.x + tip_w > view.right() - 6.0f) tip_pos.x = view.right() - tip_w - 6.0f;
        if (tip_pos.y + tip_h > view.bottom() - 6.0f) tip_pos.y = hover_pos_.y - tip_h - 10.0f;
        tip_pos.x = std::max(view.left() + 4.0f, tip_pos.x);
        tip_pos.y = std::max(view.top() + 4.0f, tip_pos.y);
        graphics::draw_rounded_rect(list, {tip_pos.x, tip_pos.y, tip_w, tip_h}, 5.0f,
                                     ui::srgb_hex(0x20262F, 0.97f));
        graphics::draw_frame(list, {tip_pos.x, tip_pos.y, tip_w, tip_h}, 5.0f, 1.0f,
                             with_alpha(theme.accent, 0.65f));
        const xel::ui::Rect tip_clip{{tip_pos.x + 1.0f, tip_pos.y + 1.0f},
                                     {tip_w - 2.0f, tip_h - 2.0f}};
        draw_text(ctx, tip_pos + glm::vec2{8.0f, 6.0f}, 12.0f, tip, theme.text, tip_clip);
    } else if (hovered_edge_ >= 0 && hovered_edge_ < static_cast<int>(edges_.size())
               && view.contains(hover_pos_)) {
        const DrawEdge& edge = edges_[static_cast<std::size_t>(hovered_edge_)];
        const EdgeSelection sel = make_edge_selection(hovered_edge_);
        std::string tip = sel.from_label + " -> " + sel.to_label;
        if (edge.include_index >= 0 && result_ != nullptr
            && edge.include_index < static_cast<int>(result_->edges.size())) {
            const IncludeEdge& inc = result_->edges[static_cast<std::size_t>(edge.include_index)];
            tip += std::format("\nL{}  #include {}{}{}", inc.line, inc.quoted ? "\"" : "<",
                               inc.raw, inc.quoted ? "\"" : ">");
            tip += "  点击查看详情";
        } else {
            tip += std::format("\naggregate  {} includes  unused {}  点击查看详情",
                               edge.count, edge.unused);
        }
        const float tip_w = 430.0f;
        const float tip_h = 52.0f;
        glm::vec2 tip_pos = hover_pos_ + glm::vec2{14.0f, 16.0f};
        if (tip_pos.x + tip_w > view.right() - 6.0f) tip_pos.x = view.right() - tip_w - 6.0f;
        if (tip_pos.y + tip_h > view.bottom() - 6.0f) tip_pos.y = hover_pos_.y - tip_h - 10.0f;
        tip_pos.x = std::max(view.left() + 4.0f, tip_pos.x);
        tip_pos.y = std::max(view.top() + 4.0f, tip_pos.y);
        graphics::draw_rounded_rect(list, {tip_pos.x, tip_pos.y, tip_w, tip_h}, 5.0f,
                                     ui::srgb_hex(0x20262F, 0.97f));
        graphics::draw_frame(list, {tip_pos.x, tip_pos.y, tip_w, tip_h}, 5.0f, 1.0f,
                             with_alpha(theme.accent, 0.65f));
        const xel::ui::Rect tip_clip{{tip_pos.x + 1.0f, tip_pos.y + 1.0f},
                                     {tip_w - 2.0f, tip_h - 2.0f}};
        draw_text(ctx, tip_pos + glm::vec2{8.0f, 6.0f}, 12.0f, tip, theme.text, tip_clip);
    }

    // 面包屑导航
    {
        const xel::ui::Rect bar = breadcrumb_bar_rect();
        if (bar.size.x > 1.0f && bar.size.y > 1.0f) {
            graphics::draw_rounded_rect(list, {bar.pos.x, bar.pos.y, bar.size.x, bar.size.y},
                                        5.0f, ui::srgb_hex(0x1B222B, 0.96f));
            graphics::draw_frame(list, {bar.pos.x, bar.pos.y, bar.size.x, bar.size.y}, 5.0f, 1.0f,
                                 with_alpha(theme.panel_border, 0.85f));
            const auto hits = breadcrumb_hits();
            for (std::size_t i = 0; i < hits.size(); ++i) {
                const BreadcrumbHit& hit = hits[i];
                if (i > 0) {
                    draw_text(ctx, {hit.rect.pos.x - 8.0f, bar.pos.y + 6.0f}, 12.0f, "/",
                              with_alpha(muted, 0.8f), bar);
                }
                const bool is_current = i + 1 == hits.size();
                draw_text(ctx, hit.rect.pos + glm::vec2{6.0f, 6.0f}, 12.0f, hit.label,
                          is_current ? text_color : with_alpha(accent, 0.95f), hit.rect);
            }
        }
    }

    const std::string hint = mode_ == LayoutMode::Clusters
        ? "目录聚合 · 双击目录块进入文件级 · 拖动节点固定位置 · F Fit · 滚轮缩放 · 拖拽平移"
        : (mode_ == LayoutMode::Layers
               ? "Layer 布局 · 按目录层排列 卡片大小=文件数 · 同层按 in/out 排序 · 双击目录块进文件级 · F Fit · 拖拽平移"
               : (mode_ == LayoutMode::FileLayers
                      ? "Dependency layers · 左=被依赖 右=依赖方 · 同层 SCC 合并层内 · 点击节点/边看详情 · F Fit · 拖拽平移"
                      : (mode_ == LayoutMode::Focus
                             ? "Focus 邻域 · 中心=选中 左=incoming 右=outgoing 外=2-hop · 点击边看详情 · F Fit · 拖拽平移"
                             : "文件级 · 放大显示文件名/完整边细节 · 双击标题折叠 cluster · 点击节点/边看详情 · F Fit · 拖拽平移")));
    std::string final_hint = hint;
    if (dense_edges) {
        final_hint += hard_dense_edges ? "  ·  dense: simplified" : "  ·  dense: LOD";
    }
    draw_text(ctx, {view.pos.x + 12.0f, view.pos.y + view.size.y - 22.0f}, 12.0f, final_hint,
              with_alpha(muted, 0.88f), view);
    list.pop_clip();
}

bool GraphCanvas::on_mouse_down(glm::vec2 pos, int button)
{
    if (!bounds_.contains(pos)) return false;
    if (button == 1 || button == 2) {
        panning_ = true;
        pan_start_ = pos;
        pan_origin_ = pan_;
        return true;
    }
    if (button != 0) return false;
    if (needs_layout_) rebuild_layout();
    for (const BreadcrumbHit& hit : breadcrumb_hits()) {
        if (hit.rect.contains(pos)) {
            if (on_breadcrumb_activate_) on_breadcrumb_activate_(hit.path);
            return true;
        }
    }
    if (minimap_rect().contains(pos)) {
        glm::vec2 minimap_world{0.0f, 0.0f};
        if (minimap_to_world(pos, minimap_world)) {
            pan_ = bounds_.size * 0.5f - minimap_world * zoom_;
            fit_pending_ = false;
            minimap_dragging_ = true;
            return true;
        }
    }
    const glm::vec2 world = view_to_world(pos);
    int index = -1;
    if (!point_in_world_item(world, index)) {
        int edge_index = -1;
        if (point_on_world_edge(world, edge_index)) {
            select_edge(edge_index);
            return true;
        }
        clear_edge_selection();
        panning_ = true;
        pan_start_ = pos;
        pan_origin_ = pan_;
        return true;
    }
    const Item& item = items_[static_cast<std::size_t>(index)];
    if (item.aggregate) return true;
    drag_origin_ = item.rect.pos;
    drag_start_ = pos;
    dragging_moved_ = false;
    dragging_item_ = index;
    if (item.file_id >= 0) {
        const bool changed = selected_file_ != item.file_id || !selected_cluster_.empty();
        selected_file_ = item.file_id;
        selected_cluster_.clear();
        clear_edge_selection();
        if (changed && on_select_) on_select_(selected_file_);
    } else {
        const bool changed = selected_cluster_ != item.cluster_key || selected_file_ >= 0;
        selected_file_ = -1;
        selected_cluster_ = item.cluster_key;
        clear_edge_selection();
        if (changed && on_cluster_selected_) on_cluster_selected_(selected_cluster_);
    }
    return true;
}

bool GraphCanvas::on_mouse_move(glm::vec2 pos)
{
    hover_pos_ = pos;
    if (minimap_dragging_) {
        glm::vec2 minimap_world{0.0f, 0.0f};
        const xel::ui::Rect mini = minimap_rect();
        const glm::vec2 clamped{std::clamp(pos.x, mini.pos.x, mini.pos.x + mini.size.x),
                                std::clamp(pos.y, mini.pos.y, mini.pos.y + mini.size.y)};
        if (minimap_to_world(clamped, minimap_world)) {
            pan_ = bounds_.size * 0.5f - minimap_world * zoom_;
            fit_pending_ = false;
        }
        return true;
    }
    if (panning_) {
        pan_ = pan_origin_ + (pos - pan_start_);
        fit_pending_ = false;
        return true;
    }
    if (dragging_item_ >= 0 && dragging_item_ < static_cast<int>(items_.size())) {
        const glm::vec2 delta = pos - drag_start_;
        if (!dragging_moved_ && std::sqrt(delta.x * delta.x + delta.y * delta.y) > 3.0f) {
            dragging_moved_ = true;
        }
        if (dragging_moved_) {
            Item& item = items_[static_cast<std::size_t>(dragging_item_)];
            glm::vec2 next = drag_origin_ + delta / std::max(0.06f, zoom_);
            // 文件节点拖动限制在所属 cluster 框内；目录整卡/折叠卡不受限
            if (mode_ == LayoutMode::Files && item.file_id >= 0) {
                for (const ClusterBox& box : cluster_boxes_) {
                    if (box.key != item.cluster_key) continue;
                    const float min_x = box.rect.pos.x + 4.0f;
                    const float max_x = box.rect.pos.x + box.rect.size.x - item.rect.size.x - 4.0f;
                    const float min_y = box.rect.pos.y + 38.0f;
                    const float max_y = box.rect.pos.y + box.rect.size.y - item.rect.size.y - 4.0f;
                    if (max_x >= min_x) next.x = std::clamp(next.x, min_x, max_x);
                    if (max_y >= min_y) next.y = std::clamp(next.y, min_y, max_y);
                    break;
                }
            }
            item.rect.pos = next;
            const std::string key = item_pin_key(item);
            if (!key.empty()) pinned_positions_[key] = next;
            recompute_world_bounds();
        }
        return true;
    }
    if (!bounds_.contains(pos)) {
        hovered_item_ = -1;
        hovered_edge_ = -1;
        return false;
    }
    for (const BreadcrumbHit& hit : breadcrumb_hits()) {
        if (hit.rect.contains(pos)) {
            hovered_item_ = -1;
            hovered_edge_ = -1;
            return true;
        }
    }
    if (minimap_rect().contains(pos)) {
        hovered_item_ = -1;
        hovered_edge_ = -1;
        return true;
    }
    int index = -1;
    const glm::vec2 world = view_to_world(pos);
    const bool hit = point_in_world_item(world, index);
    hovered_item_ = hit ? index : -1;
    hovered_edge_ = -1;
    if (!hit && point_on_world_edge(world, index)) {
        hovered_edge_ = index;
        return true;
    }
    return hit;
}

bool GraphCanvas::on_key_down(xel::event::KeyCode key, xel::event::Modifier mods)
{
    if (key == xel::event::KeyCode::F && mods == xel::event::Modifier::None) {
        fit();
        return true;
    }
    if (key == xel::event::KeyCode::Home && mods == xel::event::Modifier::None) {
        fit();
        return true;
    }
    if (key == xel::event::KeyCode::Escape && mods == xel::event::Modifier::None) {
        clear_edge_selection();
        selected_file_ = -1;
        selected_cluster_.clear();
        hovered_item_ = -1;
        hovered_edge_ = -1;
        dragging_item_ = -1;
        dragging_moved_ = false;
        minimap_dragging_ = false;
        if (mode_ == LayoutMode::Focus) {
            needs_layout_ = true;
            rebuild_layout();
        }
        if (on_select_) on_select_(-1);
        return true;
    }
    if (key == xel::event::KeyCode::Backspace && mods == xel::event::Modifier::None) {
        const auto segments = breadcrumb_segments();
        if (!segments.empty()) {
            const std::string parent = segments.size() >= 2
                ? segments[segments.size() - 2].second : std::string{};
            if (on_breadcrumb_activate_) on_breadcrumb_activate_(parent);
            return true;
        }
    }
    return false;
}

bool GraphCanvas::on_mouse_up(glm::vec2 pos, int button)
{
    (void)pos;
    if (minimap_dragging_ && button == 0) {
        minimap_dragging_ = false;
        return true;
    }
    if (dragging_item_ >= 0 && button == 0) {
        dragging_item_ = -1;
        dragging_moved_ = false;
        return true;
    }
    if (panning_ && (button == 0 || button == 1 || button == 2)) {
        panning_ = false;
        return true;
    }
    return false;
}

bool GraphCanvas::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds_.contains(pos) || std::fabs(delta.y) < 1.0e-4f) return false;
    if (minimap_rect().contains(pos)) return false;
    apply_zoom_at(pos, std::pow(1.15f, delta.y));
    return true;
}

bool GraphCanvas::on_double_click(glm::vec2 pos, int button)
{
    if (button != 0 || !bounds_.contains(pos)) return false;
    dragging_item_ = -1;
    dragging_moved_ = false;
    minimap_dragging_ = false;
    if (needs_layout_) rebuild_layout();
    for (const BreadcrumbHit& hit : breadcrumb_hits()) {
        if (hit.rect.contains(pos)) return true;
    }
    if (minimap_rect().contains(pos)) return true;
    const glm::vec2 world = view_to_world(pos);
    if (mode_ == LayoutMode::Files) {
        for (const ClusterBox& box : cluster_boxes_) {
            const xel::ui::Rect header{box.rect.pos, {box.rect.size.x, 36.0f}};
            if (header.contains(world)) {
                const std::string key = box.key;
                toggle_cluster_collapsed(key);
                return true;
            }
        }
    }
    int index = -1;
    if (!point_in_world_item(world, index)) {
        fit();
        return true;
    }
    const Item& item = items_[static_cast<std::size_t>(index)];
    if (item.aggregate) return true;
    if (item.collapsed) {
        const std::string key = item.cluster_key;
        toggle_cluster_collapsed(key);
        return true;
    }
    if (item.file_id < 0 && on_cluster_activate_) {
        // 回调会切换视图并重建 items_，这里先拷贝 key 避免引用悬垂
        const std::string key = item.cluster_key;
        on_cluster_activate_(key);
        return true;
    }
    if (item.file_id >= 0) {
        const int file_id = item.file_id;
        focus_file(file_id);
        if (on_select_) on_select_(file_id);
        return true;
    }
    return false;
}

void GraphCanvas::on_mouse_leave()
{
    hovered_item_ = -1;
    hovered_edge_ = -1;
}
} // namespace dep_graph
