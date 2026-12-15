#include "node_canvas.hpp"

#include "graphics/shapes/box.hpp"
#include "graphics/shapes/line.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xnode
{
namespace graphics = xel::graphics;

namespace
{
constexpr float kSocketRadius = 5.0f;      // 世界单位
constexpr float kSocketHitRadius = 11.0f;  // 屏幕像素
constexpr float kMinScale = 0.35f;
constexpr float kMaxScale = 2.5f;
constexpr float kLabelSize = 11.0f; // 世界单位（绘制时乘缩放）
constexpr int kPreviewCells = 16;

constexpr glm::vec4 kBackground{0.052f, 0.056f, 0.066f, 1.0f};
constexpr glm::vec4 kGridFine{0.096f, 0.104f, 0.122f, 1.0f};
constexpr glm::vec4 kGridCoarse{0.150f, 0.164f, 0.194f, 1.0f};
constexpr glm::vec4 kNodeBody{0.140f, 0.150f, 0.176f, 1.0f};
constexpr glm::vec4 kNodeBodySelected{0.196f, 0.232f, 0.290f, 1.0f};
constexpr glm::vec4 kNodeBorder{0.248f, 0.278f, 0.332f, 1.0f};
constexpr glm::vec4 kNodeBorderSelected{0.400f, 0.640f, 1.000f, 1.0f};
constexpr glm::vec4 kText{0.880f, 0.900f, 0.932f, 1.0f};
constexpr glm::vec4 kTextMuted{0.580f, 0.620f, 0.680f, 1.0f};
constexpr glm::vec4 kSocketFloat{0.600f, 0.660f, 0.760f, 1.0f};
constexpr glm::vec4 kSocketColor{0.960f, 0.720f, 0.340f, 1.0f};
constexpr glm::vec4 kLinkFloat{0.560f, 0.610f, 0.700f, 1.0f};
constexpr glm::vec4 kLinkColor{0.850f, 0.670f, 0.360f, 1.0f};
constexpr glm::vec4 kBoxFill{0.350f, 0.600f, 1.000f, 0.140f};
constexpr glm::vec4 kBoxBorder{0.450f, 0.700f, 1.000f, 0.900f};

glm::vec4 socket_color(SocketType type)
{
    return type == SocketType::Color ? kSocketColor : kSocketFloat;
}

glm::vec4 link_color(SocketType type)
{
    return type == SocketType::Color ? kLinkColor : kLinkFloat;
}

// 粗折线：逐点按相邻段求法线 比逐段画矩形连接处不会有缝
void append_ribbon(graphics::DrawList& list, const std::vector<glm::vec2>& points, float width,
                   glm::vec4 color)
{
    if (points.size() < 2) return;
    list.set_texture(graphics::kWhiteTexture);
    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const float half = width * 0.5f;
    const glm::vec4 premultiplied = graphics::premultiply_color(color);

    for (std::size_t i = 0; i < points.size(); ++i) {
        const glm::vec2 prev = points[i == 0 ? 0 : i - 1];
        const glm::vec2 next = points[i + 1 < points.size() ? i + 1 : points.size() - 1];
        glm::vec2 tangent = next - prev;
        const float length = glm::length(tangent);
        tangent = length > 1.0e-6f ? tangent / length : glm::vec2{1.0f, 0.0f};
        const glm::vec2 normal{-tangent.y, tangent.x};
        batch.add_vertex(points[i] + normal * half, premultiplied, graphics::kWhiteUv);
        batch.add_vertex(points[i] - normal * half, premultiplied, graphics::kWhiteUv);
    }

    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const auto a = static_cast<uint32_t>(base + i * 2);
        batch.indices.insert(batch.indices.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
    }
}

// 三次贝塞尔（控制点沿水平方向外推）→ 采样成折线
void append_link_curve(graphics::DrawList& list, glm::vec2 from, glm::vec2 to, float width,
                       glm::vec4 color)
{
    const float reach = std::max(40.0f, std::abs(to.x - from.x) * 0.55f);
    const glm::vec2 c0{from.x + reach, from.y};
    const glm::vec2 c1{to.x - reach, to.y};

    constexpr int kSegments = 28;
    std::vector<glm::vec2> points;
    points.reserve(kSegments + 1);
    for (int i = 0; i <= kSegments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSegments);
        const float u = 1.0f - t;
        points.push_back(from * (u * u * u) + c0 * (3.0f * u * u * t) + c1 * (3.0f * u * t * t) +
                         to * (t * t * t));
    }
    append_ribbon(list, points, width, color);
}

void append_rect(graphics::DrawList& list, glm::vec2 pos, glm::vec2 size, glm::vec4 color)
{
    if (size.x <= 0.0f || size.y <= 0.0f) return;
    graphics::append_rounded_rect(list, {pos.x, pos.y, size.x, size.y}, 0.0f, color);
}
} // namespace

NodeCanvas::NodeCanvas(Graph& graph) : graph_{&graph} {}

bool NodeCanvas::modifiers_shift() const
{
    const xel::ui::UIContext* ctx = context();
    if (ctx == nullptr) return false;
    return xel::event::has_modifier(ctx->modifiers, xel::event::Modifier::Shift);
}

bool NodeCanvas::is_selected(int id) const
{
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}

void NodeCanvas::set_selection(std::vector<int> ids)
{
    selection_ = std::move(ids);
    std::erase_if(selection_, [this](int id) { return graph_->find(id) == nullptr; });
}

void NodeCanvas::frame_all()
{
    if (graph_->nodes.empty() || bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) {
        reset_view();
        return;
    }

    glm::vec2 min{1.0e9f, 1.0e9f};
    glm::vec2 max{-1.0e9f, -1.0e9f};
    for (const xnode::Node& node : graph_->nodes) {
        const NodeLayout layout = node_layout(node);
        min = glm::min(min, node.pos);
        max = glm::max(max, node.pos + glm::vec2{layout.width, layout.height});
    }
    const glm::vec2 content = glm::max(max - min, glm::vec2{1.0f});
    constexpr float kMargin = 48.0f;
    const glm::vec2 available = bounds_.size - glm::vec2{kMargin * 2.0f};
    scale_ = std::clamp(std::min(available.x / content.x, available.y / content.y), kMinScale,
                        kMaxScale);
    const glm::vec2 content_center = (min + max) * 0.5f;
    offset_ = bounds_.pos + bounds_.size * 0.5f - content_center * scale_;
}

void NodeCanvas::reset_view()
{
    scale_ = 1.0f;
    offset_ = bounds_.pos + glm::vec2{120.0f, 90.0f};
}

int NodeCanvas::node_at(glm::vec2 view_pos) const
{
    const glm::vec2 world = to_world(view_pos);
    for (auto it = graph_->nodes.rbegin(); it != graph_->nodes.rend(); ++it) {
        const NodeLayout layout = node_layout(*it);
        const glm::vec2 local = world - it->pos;
        if (local.x < 0.0f || local.y < 0.0f || local.x > layout.width ||
            local.y > layout.height) {
            continue;
        }
        return it->id;
    }
    return -1;
}

NodeCanvas::SocketRef NodeCanvas::socket_at(glm::vec2 view_pos) const
{
    SocketRef best;
    float best_distance = kSocketHitRadius;
    for (auto it = graph_->nodes.rbegin(); it != graph_->nodes.rend(); ++it) {
        const NodeDef& def = node_def(it->kind);
        const NodeLayout layout = node_layout(*it);
        for (std::size_t i = 0; i < layout.inputs.size(); ++i) {
            const float distance = glm::distance(to_view(it->pos + layout.inputs[i]), view_pos);
            if (distance <= best_distance) {
                best_distance = distance;
                best = SocketRef{it->id, static_cast<int>(i), false};
            }
        }
        for (std::size_t i = 0; i < layout.outputs.size(); ++i) {
            const float distance = glm::distance(to_view(it->pos + layout.outputs[i]), view_pos);
            if (distance <= best_distance) {
                best_distance = distance;
                best = SocketRef{it->id, static_cast<int>(i), true};
            }
        }
        (void)def;
    }
    return best;
}

// ── 交互 ──────────────────────────────────────────────────────────

bool NodeCanvas::on_mouse_down(glm::vec2 pos, int button)
{
    if (!bounds_.contains(pos)) return false;
    cursor_view_ = pos;

    if (button == 2) { // 中键平移
        drag_ = Drag::Pan;
        pan_start_offset_ = offset_;
        drag_start_view_ = pos;
        return true;
    }
    if (button != 0) return false;

    if (const SocketRef socket = socket_at(pos); socket.valid()) {
        if (!socket.output) {
            // 从已有连线的输入口拖出 = 摘下来重新接
            Link source;
            if (graph_->detach_input(socket.node, socket.socket, source)) {
                link_from_ = SocketRef{source.from_node, source.from_socket, true};
                link_to_input_ = false;
                drag_ = Drag::Link;
                return true;
            }
            link_from_ = socket;
            link_to_input_ = true;
            drag_ = Drag::Link;
            return true;
        }
        link_from_ = socket;
        link_to_input_ = false;
        drag_ = Drag::Link;
        return true;
    }

    if (const int id = node_at(pos); id >= 0) {
        const bool shift = modifiers_shift();
        if (shift) {
            if (is_selected(id)) std::erase(selection_, id);
            else selection_.push_back(id);
        } else if (!is_selected(id)) {
            selection_ = {id};
        }
        graph_->raise(id); // 点到谁谁到最上层
        move_origins_.clear();
        for (const int selected : selection_) {
            if (const xnode::Node* node = graph_->find(selected)) {
                move_origins_.push_back(MoveOrigin{selected, node->pos});
            }
        }
        drag_ = Drag::Move;
        drag_start_view_ = pos;
        return true;
    }

    if (!modifiers_shift()) selection_.clear();
    drag_ = Drag::Box;
    drag_start_view_ = pos;
    return true;
}

bool NodeCanvas::on_mouse_move(glm::vec2 pos)
{
    cursor_view_ = pos;
    switch (drag_) {
        case Drag::Pan:
            offset_ = pan_start_offset_ + (pos - drag_start_view_);
            return true;
        case Drag::Move: {
            const glm::vec2 delta = (pos - drag_start_view_) / scale_;
            for (const MoveOrigin& origin : move_origins_) {
                if (xnode::Node* node = graph_->find(origin.node)) node->pos = origin.pos + delta;
            }
            return true;
        }
        case Drag::Link:
        case Drag::Box:
            return true;
        case Drag::None:
            break;
    }
    return false;
}

bool NodeCanvas::on_mouse_up(glm::vec2 pos, int button)
{
    cursor_view_ = pos;
    if (drag_ == Drag::Pan && button == 2) {
        drag_ = Drag::None;
        return true;
    }
    if (button != 0) return false;

    if (drag_ == Drag::Move) {
        drag_ = Drag::None;
        return true;
    }
    if (drag_ == Drag::Link) {
        const SocketRef target = socket_at(pos);
        if (target.valid() && target.output != link_from_.output) {
            const SocketRef& out = link_from_.output ? link_from_ : target;
            const SocketRef& in = link_from_.output ? target : link_from_;
            graph_->connect(out.node, out.socket, in.node, in.socket);
        }
        drag_ = Drag::None;
        return true;
    }
    if (drag_ == Drag::Box) {
        const glm::vec2 a = to_world(drag_start_view_);
        const glm::vec2 b = to_world(pos);
        const glm::vec2 min = glm::min(a, b);
        const glm::vec2 max = glm::max(a, b);
        if (glm::distance(drag_start_view_, pos) > 3.0f) {
            for (const xnode::Node& node : graph_->nodes) {
                const NodeLayout layout = node_layout(node);
                const bool overlap = node.pos.x < max.x && node.pos.x + layout.width > min.x &&
                                     node.pos.y < max.y && node.pos.y + layout.height > min.y;
                if (overlap && !is_selected(node.id)) selection_.push_back(node.id);
            }
        }
        drag_ = Drag::None;
        return true;
    }
    return false;
}

bool NodeCanvas::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds_.contains(pos)) return false;
    if (std::fabs(delta.y) < 1.0e-4f) return false;
    const glm::vec2 anchor = to_world(pos);
    scale_ = std::clamp(scale_ * std::pow(1.15f, delta.y), kMinScale, kMaxScale);
    offset_ = pos - anchor * scale_; // 光标下的世界点保持不动
    return true;
}

bool NodeCanvas::on_key_down(xel::event::KeyCode key, xel::event::Modifier mods)
{
    using xel::event::KeyCode;
    using xel::event::Modifier;
    if (key == KeyCode::Delete || key == KeyCode::Backspace) {
        for (const int id : selection_) graph_->remove(id);
        selection_.clear();
        return true;
    }
    if (key == KeyCode::Home || key == KeyCode::F) {
        frame_all();
        return true;
    }
    if (key == KeyCode::A && xel::event::has_modifier(mods, Modifier::Control)) {
        selection_.clear();
        for (const xnode::Node& node : graph_->nodes) selection_.push_back(node.id);
        return true;
    }
    return false;
}

bool NodeCanvas::on_right_click(glm::vec2 pos)
{
    if (!bounds_.contains(pos)) return false;
    cursor_view_ = pos;
    if (!is_enabled()) return false;
    if (on_context_menu_) on_context_menu_(pos, node_at(pos));
    return true;
}

xel::ui::CursorShape NodeCanvas::cursor_at(glm::vec2 pos) const
{
    (void)pos;
    return xel::ui::CursorShape::Arrow;
}

// ── 绘制 ──────────────────────────────────────────────────────────

void NodeCanvas::draw_grid(xel::graphics::DrawList& list, const xel::ui::Theme& theme) const
{
    (void)theme;
    // 自适应格距：屏幕上间距保持在 [24, 48) 像素之间
    float step = 20.0f;
    while (step * scale_ < 24.0f) step *= 2.0f;
    while (step * scale_ >= 48.0f) step *= 0.5f;

    const glm::vec2 origin = to_world(bounds_.pos);
    const glm::vec2 far = to_world(bounds_.pos + bounds_.size);
    const float x0 = std::floor(origin.x / step) * step;
    const float y0 = std::floor(origin.y / step) * step;

    const int columns = static_cast<int>((far.x - x0) / step) + 1;
    const int rows = static_cast<int>((far.y - y0) / step) + 1;
    if (columns <= 0 || rows <= 0 || columns > 400 || rows > 400) return; // 缩放异常时不画

    for (int i = 0; i < columns; ++i) {
        const float world_x = x0 + static_cast<float>(i) * step;
        const float view_x = to_view({world_x, 0.0f}).x;
        // 每 5 格一根粗线 提供尺度感
        const bool coarse = std::fmod(std::fabs(world_x / step), 5.0f) < 0.5f;
        graphics::Line{view_x, bounds_.pos.y, view_x, bounds_.pos.y + bounds_.size.y, 1.0f,
                       coarse ? kGridCoarse : kGridFine}
            .append_to(list);
    }
    for (int i = 0; i < rows; ++i) {
        const float world_y = y0 + static_cast<float>(i) * step;
        const float view_y = to_view({0.0f, world_y}).y;
        const bool coarse = std::fmod(std::fabs(world_y / step), 5.0f) < 0.5f;
        graphics::Line{bounds_.pos.x, view_y, bounds_.pos.x + bounds_.size.x, view_y, 1.0f,
                       coarse ? kGridCoarse : kGridFine}
            .append_to(list);
    }
}

void NodeCanvas::draw_link(xel::graphics::DrawList& list, glm::vec2 from, glm::vec2 to,
                           glm::vec4 color) const
{
    append_link_curve(list, from, to, std::max(1.6f, 2.4f * scale_), color);
}

void NodeCanvas::draw_node(xel::ui::PaintContext& ctx, const xnode::Node& node) const
{
    xel::graphics::DrawList& list = ctx.list;
    const NodeDef& def = node_def(node.kind);
    const NodeLayout layout = node_layout(node);
    const bool selected = is_selected(node.id);

    const glm::vec2 origin = to_view(node.pos);
    const glm::vec2 size{layout.width * scale_, layout.height * scale_};
    const float radius = 6.0f * scale_;
    const float header = layout.header * scale_;

    // 主体
    graphics::append_rounded_rect(list, {origin.x, origin.y, size.x, size.y}, radius,
                                  selected ? kNodeBodySelected : kNodeBody);
    // 标题条：先画「高 = header + radius」的圆角矩形 再用底色盖掉下面 radius 那一条
    // 这样上圆角跟主体一致 下边是平的
    graphics::append_rounded_rect(list, {origin.x, origin.y, size.x, header + radius}, radius,
                                  def.accent);
    append_rect(list, {origin.x, origin.y + header}, {size.x, radius},
                selected ? kNodeBodySelected : kNodeBody);
    // 边框
    graphics::append_rounded_ring(list, {origin.x, origin.y, size.x, size.y}, radius,
                                  std::max(1.0f, 1.2f * scale_),
                                  selected ? kNodeBorderSelected : kNodeBorder);

    const float text_size = std::max(6.0f, kLabelSize * scale_);
    const float pad = layout.padding * scale_;

    // 标题
    if (ctx.atlas != nullptr && ctx.atlas->valid()) {
        ctx.atlas->append_text(list, origin.x + pad, origin.y + (layout.header - kLabelSize) * 0.5f * scale_,
                               text_size, def.title, kText);
    }

    // 插口
    const float socket_radius = std::max(2.0f, kSocketRadius * scale_);
    const float row_height = layout.row * scale_;
    const float first_row = origin.y + layout.header * scale_ + pad + row_height * 0.5f;

    for (std::size_t i = 0; i < layout.inputs.size(); ++i) {
        const glm::vec2 p{origin.x, first_row + static_cast<float>(i) * row_height};
        const SocketType type = def.inputs[i].type;
        graphics::append_rounded_rect(list, {p.x - socket_radius, p.y - socket_radius,
                                             socket_radius * 2.0f, socket_radius * 2.0f},
                                      socket_radius, socket_color(type));
        if (ctx.atlas != nullptr && ctx.atlas->valid()) {
            ctx.atlas->append_text(list, p.x + socket_radius + 4.0f,
                                   p.y - text_size * 0.5f - 1.0f, text_size * 0.92f,
                                   def.inputs[i].name, kTextMuted);
        }
    }
    for (std::size_t i = 0; i < layout.outputs.size(); ++i) {
        const glm::vec2 p{origin.x + size.x, first_row + static_cast<float>(i) * row_height};
        const SocketType type = def.outputs[i].type;
        graphics::append_rounded_rect(list, {p.x - socket_radius, p.y - socket_radius,
                                             socket_radius * 2.0f, socket_radius * 2.0f},
                                      socket_radius, socket_color(type));
        if (ctx.atlas != nullptr && ctx.atlas->valid()) {
            const glm::vec2 text =
                ctx.atlas->measure(def.outputs[i].name, text_size * 0.92f);
            ctx.atlas->append_text(list, p.x - socket_radius - 4.0f - text.x,
                                   p.y - text_size * 0.5f - 1.0f, text_size * 0.92f,
                                   def.outputs[i].name, kTextMuted);
        }
    }

    // 额外内容区（插口行下面）
    const std::size_t rows = std::max(def.inputs.size(), def.outputs.size());
    const float extra_top = origin.y + layout.header * scale_ + pad + row_height * static_cast<float>(rows) + pad * 0.5f;

    if (node.kind == NodeKind::Rgb) {
        const glm::vec4 color = node.color;
        graphics::append_rounded_rect(list, {origin.x + pad, extra_top, size.x - pad * 2.0f,
                                             std::max(6.0f, 18.0f * scale_)},
                                      3.0f * scale_, color);
    } else if (node.kind == NodeKind::Value) {
        // 值条：0..1
        const float bar_w = (size.x - pad * 2.0f) * std::clamp(node.value, 0.0f, 1.0f);
        append_rect(list, {origin.x + pad, extra_top}, {size.x - pad * 2.0f, 6.0f * scale_},
                    {0.10f, 0.11f, 0.13f, 1.0f});
        append_rect(list, {origin.x + pad, extra_top}, {bar_w, 6.0f * scale_},
                    {0.40f, 0.64f, 1.0f, 1.0f});
        if (ctx.atlas != nullptr && ctx.atlas->valid()) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(node.value));
            ctx.atlas->append_text(list, origin.x + pad, extra_top + 8.0f * scale_, text_size * 0.9f,
                                   buffer, kTextMuted);
        }
    } else if (node.kind == NodeKind::Math) {
        if (ctx.atlas != nullptr && ctx.atlas->valid()) {
            ctx.atlas->append_text(list, origin.x + pad, extra_top + 2.0f * scale_, text_size * 0.92f,
                                   math_op_name(static_cast<int>(node.value + 0.5f)), kTextMuted);
        }
    } else if (node.kind == NodeKind::Preview) {
        const float grid_size = std::max(8.0f, 96.0f * scale_);
        const glm::vec2 grid_origin{origin.x + pad, extra_top};
        const float cell = grid_size / static_cast<float>(kPreviewCells);
        for (int j = 0; j < kPreviewCells; ++j) {
            for (int i = 0; i < kPreviewCells; ++i) {
                const glm::vec2 uv{(static_cast<float>(i) + 0.5f) / static_cast<float>(kPreviewCells),
                                   (static_cast<float>(j) + 0.5f) / static_cast<float>(kPreviewCells)};
                const glm::vec4 color = evaluate_input(*graph_, node.id, 0, uv);
                append_rect(list, {grid_origin.x + static_cast<float>(i) * cell,
                                   grid_origin.y + static_cast<float>(j) * cell},
                            {cell + 0.5f, cell + 0.5f}, color);
            }
        }
        graphics::append_rounded_ring(list,
                                      {grid_origin.x, grid_origin.y, grid_size, grid_size}, 0.0f,
                                      1.0f, kNodeBorder);
    }
}

void NodeCanvas::draw_hud(xel::ui::PaintContext& ctx) const
{
    if (ctx.atlas == nullptr || !ctx.atlas->valid()) return;
    const float size = 13.0f;
    char buffer[192];
    std::snprintf(buffer, sizeof(buffer), "%zu 节点 · %zu 连线 · %zu 选中 · 缩放 %.0f%%",
                  graph_->nodes.size(), graph_->links.size(), selection_.size(),
                  static_cast<double>(scale_ * 100.0f));
    ctx.atlas->append_text(ctx.list, bounds_.pos.x + 14.0f, bounds_.pos.y + 12.0f, size, buffer,
                           kTextMuted);
    ctx.atlas->append_text(
        ctx.list, bounds_.pos.x + 14.0f, bounds_.pos.y + bounds_.size.y - size - 12.0f, size,
        "左键拖节点 / 拖插口连线 / 拖空白框选 · 中键平移 · 滚轮缩放 · 右键加节点 · Delete 删除 · F 框全",
        kTextMuted);
}

void NodeCanvas::paint(xel::ui::PaintContext& ctx) const
{
    xel::graphics::DrawList& list = ctx.list;
    const glm::vec4 area{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
    if (area.z <= 1.0f || area.w <= 1.0f) return;

    list.push_clip(area);
    append_rect(list, bounds_.pos, bounds_.size, kBackground);
    draw_grid(list, ctx.theme);

    // 连线在节点下面
    for (const Link& link : graph_->links) {
        const xnode::Node* from = graph_->find(link.from_node);
        const xnode::Node* to = graph_->find(link.to_node);
        if (from == nullptr || to == nullptr) continue;
        const NodeLayout from_layout = node_layout(*from);
        const NodeLayout to_layout = node_layout(*to);
        if (link.from_socket >= static_cast<int>(from_layout.outputs.size()) ||
            link.to_socket >= static_cast<int>(to_layout.inputs.size())) {
            continue;
        }
        const SocketType type =
            node_def(from->kind).outputs[static_cast<std::size_t>(link.from_socket)].type;
        const glm::vec2 from_view =
            to_view(from->pos + from_layout.outputs[static_cast<std::size_t>(link.from_socket)]);
        const glm::vec2 to_view_pos =
            to_view(to->pos + to_layout.inputs[static_cast<std::size_t>(link.to_socket)]);
        draw_link(list, from_view, to_view_pos, link_color(type));
    }

    for (const xnode::Node& node : graph_->nodes) draw_node(ctx, node);

    // 拖拽中的连线 / 框选（压在最上层）
    if (drag_ == Drag::Link && link_from_.valid()) {
        const xnode::Node* node = graph_->find(link_from_.node);
        if (node != nullptr) {
            const NodeLayout layout = node_layout(*node);
            const NodeDef& def = node_def(node->kind);
            glm::vec2 anchor = node->pos;
            SocketType type = SocketType::Float;
            if (link_from_.output && link_from_.socket < static_cast<int>(layout.outputs.size())) {
                anchor += layout.outputs[static_cast<std::size_t>(link_from_.socket)];
                type = def.outputs[static_cast<std::size_t>(link_from_.socket)].type;
            } else if (link_from_.socket < static_cast<int>(layout.inputs.size())) {
                anchor += layout.inputs[static_cast<std::size_t>(link_from_.socket)];
                type = def.inputs[static_cast<std::size_t>(link_from_.socket)].type;
            }
            const glm::vec2 anchor_view = to_view(anchor);
            const bool from_left = link_to_input_;
            if (from_left) draw_link(list, cursor_view_, anchor_view, link_color(type));
            else draw_link(list, anchor_view, cursor_view_, link_color(type));
        }
    }
    if (drag_ == Drag::Box) {
        const glm::vec2 min = glm::min(drag_start_view_, cursor_view_);
        const glm::vec2 max = glm::max(drag_start_view_, cursor_view_);
        append_rect(list, min, max - min, kBoxFill);
        graphics::append_rounded_ring(list, {min.x, min.y, max.x - min.x, max.y - min.y}, 0.0f,
                                      1.0f, kBoxBorder);
    }

    draw_hud(ctx);
    list.pop_clip();
}
} // namespace xnode
