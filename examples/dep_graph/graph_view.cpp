#include "graph_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <utility>

namespace dep_graph
{
namespace graphics = xel::graphics;
namespace ui = xel::ui;

namespace
{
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
        fit_pending_ = true;
    }
    hovered_item_ = -1;
    needs_layout_ = true;
    rebuild_layout();
}

void GraphCanvas::focus_first_match()
{
    if (needs_layout_) rebuild_layout();
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[static_cast<std::size_t>(i)];
        if (!item.matches_search) continue;
        if (item.file_id >= 0) {
            selected_file_ = item.file_id;
            selected_cluster_.clear();
            focus_file(item.file_id);
            if (on_select_) on_select_(item.file_id);
        } else {
            selected_file_ = -1;
            selected_cluster_ = item.cluster_key;
            const glm::vec2 center = item.rect.pos + item.rect.size * 0.5f;
            zoom_ = std::max(zoom_, 1.0f);
            pan_ = bounds_.size * 0.5f - center * zoom_;
            fit_pending_ = false;
            if (on_cluster_selected_) on_cluster_selected_(item.cluster_key);
        }
        break;
    }
}

void GraphCanvas::refresh_result()
{
    needs_layout_ = true;
    rebuild_layout();
}

void GraphCanvas::set_layout_mode(LayoutMode mode)
{
    if (mode_ == mode) return;
    mode_ = mode;
    selected_cluster_.clear();
    hovered_item_ = -1;
    needs_layout_ = true;
    fit_pending_ = true;
    rebuild_layout();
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
}

void GraphCanvas::rebuild_layout()
{
    if (!needs_layout_) return;
    needs_layout_ = false;
    items_.clear();
    cluster_boxes_.clear();
    edges_.clear();
    file_to_item_.clear();
    if (result_ == nullptr) return;
    if (mode_ == LayoutMode::Clusters) rebuild_cluster_layout();
    else rebuild_file_layout();
    for (Item& item : items_) {
        if (search_.empty()) {
            item.matches_search = true;
        } else {
            const std::string hay =
                lower_copy(item.label + " " + item.full_label + " " + item.cluster_key);
            item.matches_search = hay.find(search_) != std::string::npos;
        }
    }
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

    const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(
        static_cast<double>(std::max<std::size_t>(1, groups.size()))))));
    const glm::vec2 cell_size{210.0f, 82.0f};
    const float gap_x = 28.0f;
    const float gap_y = 24.0f;
    const float origin_x = 40.0f;
    const float origin_y = 40.0f;

    std::unordered_map<std::string, int> cluster_to_item;
    int index = 0;
    for (const auto& [key, files] : groups) {
        Item item;
        item.file_id = -1;
        item.cluster_key = key;
        item.label = key;
        item.full_label = key;
        item.header = false;
        const int count = static_cast<int>(files.size());
        int unused = 0;
        bool cycle = false;
        for (const int file_id : files) {
            if (file_id < 0 || file_id >= static_cast<int>(result_->nodes.size())) continue;
            const FileNode& node = result_->nodes[static_cast<std::size_t>(file_id)];
            unused += node.semantic_unused;
            cycle = cycle || node.in_cycle;
        }
        item.unused = unused;
        item.cycle = cycle;
        item.label = key + "  [" + std::to_string(count) + "]";
        const int col = index % cols;
        const int row = index / cols;
        item.rect = {{origin_x + static_cast<float>(col) * (cell_size.x + gap_x),
                      origin_y + static_cast<float>(row) * (cell_size.y + gap_y)},
                     cell_size};
        cluster_to_item[key] = static_cast<int>(items_.size());
        items_.push_back(std::move(item));
        ++index;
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
        edges_.push_back(edge);
    }

    world_min_ = {0.0f, 0.0f};
    world_max_ = {0.0f, 0.0f};
    for (const Item& item : items_) {
        world_max_.x = std::max(world_max_.x, item.rect.pos.x + item.rect.size.x);
        world_max_.y = std::max(world_max_.y, item.rect.pos.y + item.rect.size.y);
    }
}

void GraphCanvas::rebuild_file_layout()
{
    if (result_ == nullptr) return;
    std::map<std::string, std::vector<int>> groups;
    for (const FileNode& node : result_->nodes) {
        groups[cluster_key_for(node.rel_path)].push_back(node.id);
    }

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

    for (auto& [key, files] : groups) {
        std::sort(files.begin(), files.end(), [&](int a, int b) {
            return result_->nodes[static_cast<std::size_t>(a)].rel_path
                < result_->nodes[static_cast<std::size_t>(b)].rel_path;
        });
        const int count = static_cast<int>(files.size());
        const int cols = std::min(4, std::max(1, static_cast<int>(std::ceil(
            std::sqrt(static_cast<double>(std::max(1, count)))))));
        const int rows = (count + cols - 1) / cols;
        const float box_w = pad * 2.0f + static_cast<float>(cols) * cell_w
            + static_cast<float>(cols - 1) * gap_x;
        const float box_h = pad * 2.0f + header_h + static_cast<float>(rows) * cell_h
            + static_cast<float>(std::max(0, rows - 1)) * gap_y;
        if (cursor_x > 40.0f && cursor_x + box_w > shelf_max_width) {
            cursor_x = 40.0f;
            cursor_y += row_height + 30.0f;
            row_height = 0.0f;
        }
        ClusterBox box;
        box.key = key;
        box.rect = {{cursor_x, cursor_y}, {box_w, box_h}};
        box.count = count;
        int cluster_unused = 0;
        for (const int file_id : files) {
            if (file_id >= 0 && file_id < static_cast<int>(result_->nodes.size())) {
                cluster_unused += result_->nodes[static_cast<std::size_t>(file_id)].semantic_unused;
            }
        }
        box.unused = cluster_unused;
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
            item.rect = {{cursor_x + pad + static_cast<float>(col) * (cell_w + gap_x),
                          cursor_y + pad + header_h + static_cast<float>(row) * (cell_h + gap_y)},
                         {cell_w, cell_h}};
            file_to_item_[file_id] = static_cast<int>(items_.size());
            items_.push_back(std::move(item));
        }
        cursor_x += box_w + 30.0f;
        row_height = std::max(row_height, box_h);
    }

    for (const IncludeEdge& edge : result_->edges) {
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
        edges_.push_back(de);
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
    const glm::vec2 span = world_max_ - world_min_;
    const float margin = 28.0f;
    const float avail_w = std::max(1.0f, bounds_.size.x - margin * 2.0f);
    const float avail_h = std::max(1.0f, bounds_.size.y - margin * 2.0f);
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
    const auto it = file_to_item_.find(file_id);
    if (it == file_to_item_.end() || it->second < 0
        || it->second >= static_cast<int>(items_.size())) {
        return;
    }
    const Item& item = items_[static_cast<std::size_t>(it->second)];
    const glm::vec2 world_center = item.rect.pos + item.rect.size * 0.5f;
    zoom_ = std::max(zoom_, 1.0f);
    pan_ = bounds_.size * 0.5f - world_center * zoom_;
    selected_file_ = file_id;
    selected_cluster_.clear();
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
        draw_text(ctx, view.pos + glm::vec2{20.0f, 20.0f}, 16.0f,
                  "点击 Analyze 生成依赖图（默认排除 build* / _deps / external / assets / docs / scripts / examples / interpreter / tools）",
                  muted, view);
        list.pop_clip();
        return;
    }

    int selected_item = -1;
    if (selected_file_ >= 0) {
        const auto it = file_to_item_.find(selected_file_);
        if (it != file_to_item_.end()) selected_item = it->second;
    } else if (!selected_cluster_.empty()) {
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            if (items_[static_cast<std::size_t>(i)].cluster_key == selected_cluster_
                && items_[static_cast<std::size_t>(i)].file_id < 0) {
                selected_item = i;
                break;
            }
        }
    }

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

    if (mode_ == LayoutMode::Files) {
        for (const ClusterBox& box : cluster_boxes_) {
            const xel::ui::Rect screen = world_rect_to_view(box.rect);
            const xel::ui::Rect clipped = screen.intersect(view);
            if (clipped.size.x <= 0.0f || clipped.size.y <= 0.0f) continue;
            graphics::draw_rounded_rect(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                        6.0f, cluster_fill);
            graphics::draw_frame(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                                 6.0f, 1.0f, cluster_border);
            if (show_labels_ && screen.size.x > 80.0f) {
                const std::string label = box.key + " [" + std::to_string(box.count) + "]";
                draw_text(ctx, screen.pos + glm::vec2{8.0f, 4.0f}, 13.0f, label, accent,
                          {{screen.pos.x, screen.pos.y}, {screen.size.x, 22.0f}});
            }
        }
    }

    auto segment_visible = [&](glm::vec2 a, glm::vec2 b) {
        const float min_x = std::min(a.x, b.x);
        const float max_x = std::max(a.x, b.x);
        const float min_y = std::min(a.y, b.y);
        const float max_y = std::max(a.y, b.y);
        return max_x >= view.left() && min_x <= view.right()
            && max_y >= view.top() && min_y <= view.bottom();
    };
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
        if (dim_unrelated_ && selected_item >= 0 && !neighbor[static_cast<std::size_t>(i)]
            && selected_item != i) {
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
        const glm::vec4 border = selected ? with_alpha(ui::srgb_hex(0xFFFFFF), 1.0f)
                                         : with_alpha(item.unused > 0 ? unused_node_border : theme.panel_border,
                                                      selected ? 1.0f : 0.75f);
        graphics::draw_frame(list, {screen.pos.x, screen.pos.y, screen.size.x, screen.size.y},
                             radius, selected ? 2.0f : 1.0f, with_alpha(border, alpha));
    }

    // 箭头线与边在节点圆角矩形之上 文件级视图默认只画选中/悬停相关边
    for (const DrawEdge& edge : edges_) {
        if (edge.from < 0 || edge.to < 0 || edge.from >= static_cast<int>(items_.size())
            || edge.to >= static_cast<int>(items_.size())) {
            continue;
        }
        const Item& a = items_[static_cast<std::size_t>(edge.from)];
        const Item& b = items_[static_cast<std::size_t>(edge.to)];
        // 搜索只做节点淡化 不再截断边 否则跨区域依赖会消失
        const bool search_dim = !search_.empty() && !(a.matches_search && b.matches_search);
        const bool related = selected_item >= 0
            && (edge.from == selected_item || edge.to == selected_item);
        const bool hovered_edge = hovered_item_ >= 0
            && (edge.from == hovered_item_ || edge.to == hovered_item_);
        if (!show_all_edges_ && mode_ == LayoutMode::Files && !related && !hovered_edge) continue;
        const glm::vec2 ca = world_to_view(a.rect.pos + a.rect.size * 0.5f);
        const glm::vec2 cb = world_to_view(b.rect.pos + b.rect.size * 0.5f);
        if (!segment_visible(ca, cb)) continue;
        const bool highlighted = related || hovered_edge;
        glm::vec4 color = edge.unused > 0
            ? with_alpha(unused_edge, highlighted ? 0.98f : 0.55f)
            : (related ? selected_edge
                       : (hovered_edge ? with_alpha(selected_edge, 0.72f)
                                       : with_alpha(base_edge, show_all_edges_ ? 0.42f : 0.28f)));
        if (search_dim && !highlighted) color.a *= 0.5f;
        const float thickness = related ? 1.8f : (hovered_edge ? 1.4f : 1.0f);
        graphics::draw_line(list, ca, cb, color, thickness);
        if (show_arrows_ && highlighted) arrowhead(ca, cb, color);
    }

    // 标签最后画 保证文字不被边/箭头盖住
    if (show_labels_)
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[static_cast<std::size_t>(i)];
        const xel::ui::Rect screen = world_rect_to_view(item.rect);
        const xel::ui::Rect clipped = screen.intersect(view);
        if (clipped.size.x <= 1.0f || clipped.size.y <= 1.0f) continue;
        if (!(screen.size.y >= 11.0f && screen.size.x >= 44.0f)) continue;
        const bool selected = i == selected_item;
        const float alpha = item_alpha(i, item);
        std::string label = item.label;
        if (item.file_id < 0) {
            if (item.unused > 0) label += "  unused " + std::to_string(item.unused);
        } else if (item.unused > 0) {
            label += "  !" + std::to_string(item.unused);
        }
        const xel::ui::Rect clip_rect{{screen.pos.x + 2.0f, screen.pos.y},
                                      {std::max(0.0f, screen.size.x - 4.0f), screen.size.y}};
        draw_text(ctx, screen.pos + glm::vec2{7.0f, std::max(2.0f, (screen.size.y - 14.0f) * 0.5f)},
                  item.file_id < 0 ? 13.0f : 12.0f, label,
                  with_alpha(text_color, alpha), clip_rect);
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
        } else {
            tip += std::format("\ncluster  neighbours {}", item.unused);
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

    const std::string hint = mode_ == LayoutMode::Clusters
        ? "目录聚合 · 双击目录块进入文件级 · F Fit · 滚轮缩放 · 拖拽平移 · 蓝=header 绿=source 红=cycle 橙=unused"
        : "文件级 · 点击节点看邻域/详情 · F Fit · 左栏 All edges/Arrows/Labels · 滚轮缩放 · 拖拽平移";
    draw_text(ctx, {view.pos.x + 12.0f, view.pos.y + view.size.y - 22.0f}, 12.0f, hint,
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
    const glm::vec2 world = view_to_world(pos);
    int index = -1;
    if (!point_in_world_item(world, index)) {
        panning_ = true;
        pan_start_ = pos;
        pan_origin_ = pan_;
        return true;
    }
    const Item& item = items_[static_cast<std::size_t>(index)];
    if (item.file_id >= 0) {
        selected_file_ = item.file_id;
        selected_cluster_.clear();
        if (on_select_) on_select_(selected_file_);
    } else {
        selected_file_ = -1;
        selected_cluster_ = item.cluster_key;
        if (on_cluster_selected_) on_cluster_selected_(selected_cluster_);
    }
    return true;
}

bool GraphCanvas::on_mouse_move(glm::vec2 pos)
{
    hover_pos_ = pos;
    if (panning_) {
        pan_ = pan_origin_ + (pos - pan_start_);
        fit_pending_ = false;
        return true;
    }
    if (!bounds_.contains(pos)) {
        hovered_item_ = -1;
        return false;
    }
    int index = -1;
    const glm::vec2 world = view_to_world(pos);
    const bool hit = point_in_world_item(world, index);
    hovered_item_ = hit ? index : -1;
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
        selected_file_ = -1;
        selected_cluster_.clear();
        hovered_item_ = -1;
        if (on_select_) on_select_(-1);
        return true;
    }
    return false;
}

bool GraphCanvas::on_mouse_up(glm::vec2 pos, int button)
{
    (void)pos;
    if (panning_ && (button == 0 || button == 1 || button == 2)) {
        panning_ = false;
        return true;
    }
    return false;
}

bool GraphCanvas::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds_.contains(pos) || std::fabs(delta.y) < 1.0e-4f) return false;
    apply_zoom_at(pos, std::pow(1.15f, delta.y));
    return true;
}

bool GraphCanvas::on_double_click(glm::vec2 pos, int button)
{
    if (button != 0 || !bounds_.contains(pos)) return false;
    if (needs_layout_) rebuild_layout();
    int index = -1;
    if (!point_in_world_item(view_to_world(pos), index)) {
        fit();
        return true;
    }
    const Item& item = items_[static_cast<std::size_t>(index)];
    if (item.file_id < 0 && on_cluster_activate_) {
        // 回调会切换视图并重建 items_，这里先拷贝 key 避免引用悬垂
        const std::string key = item.cluster_key;
        on_cluster_activate_(key);
        return true;
    }
    if (item.file_id >= 0) {
        const int file_id = item.file_id;
        focus_file(file_id);
        return true;
    }
    return false;
}

void GraphCanvas::on_mouse_leave()
{
    hovered_item_ = -1;
}
} // namespace dep_graph
