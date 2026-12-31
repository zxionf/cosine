#include "ui/style/style.hpp"
#include "scene_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/glyphs.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>
#include <cmath>

namespace xel::ui
{
namespace
{
constexpr float kMinZoom = 0.02f;
constexpr float kMaxZoom = 16.0f;
constexpr float kFitPadding = 16.0f;

float clamp_zoom(float zoom)
{
    return std::clamp(zoom, kMinZoom, kMaxZoom);
}

void append_rotated_quad(graphics::DrawList& list, glm::vec2 top_left, glm::vec2 size, float angle,
                         glm::vec4 color, graphics::TextureHandle texture, glm::vec4 uv)
{
    list.set_texture(texture);
    auto& batch = list.batch();
    const glm::vec4 premultiplied{color.r * color.a, color.g * color.a, color.b * color.a,
                                  color.a};
    const glm::vec2 center{top_left.x + size.x * 0.5f, top_left.y + size.y * 0.5f};
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const glm::vec2 half{size.x * 0.5f, size.y * 0.5f};
    auto corner = [&](float sx, float sy) {
        const glm::vec2 v{sx * half.x, sy * half.y};
        return glm::vec2{center.x + v.x * c - v.y * s, center.y + v.x * s + v.y * c};
    };
    const glm::vec2 p0 = corner(-1.0f, -1.0f);
    const glm::vec2 p1 = corner(1.0f, -1.0f);
    const glm::vec2 p2 = corner(1.0f, 1.0f);
    const glm::vec2 p3 = corner(-1.0f, 1.0f);

    const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
    batch.vertices.push_back({p0, premultiplied, {uv.x, uv.y}});
    batch.vertices.push_back({p1, premultiplied, {uv.z, uv.y}});
    batch.vertices.push_back({p2, premultiplied, {uv.z, uv.w}});
    batch.vertices.push_back({p3, premultiplied, {uv.x, uv.w}});
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

void append_rotated_rect(graphics::DrawList& list, glm::vec2 top_left, glm::vec2 size, float angle,
                         glm::vec4 color)
{
    const glm::vec2 white = graphics::kWhiteUv;
    append_rotated_quad(list, top_left, size, angle, color,
                        graphics::kWhiteTexture,
                        glm::vec4{white.x, white.y, white.x, white.y});
}

// 旋转矩形的轴对齐包围盒：选区轮廓与命中都用它
Rect rotated_aabb(glm::vec2 top_left, glm::vec2 size, float angle)
{
    if (std::fabs(angle) < 1.0e-5f) return {top_left, size};
    const glm::vec2 center{top_left.x + size.x * 0.5f, top_left.y + size.y * 0.5f};
    const glm::vec2 half{size.x * 0.5f, size.y * 0.5f};
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const glm::vec2 corners[4] = {
        {center.x - half.x * c + half.y * s, center.y - half.x * s - half.y * c},
        {center.x + half.x * c + half.y * s, center.y + half.x * s - half.y * c},
        {center.x + half.x * c - half.y * s, center.y + half.x * s + half.y * c},
        {center.x - half.x * c - half.y * s, center.y - half.x * s + half.y * c},
    };
    glm::vec2 lo = corners[0];
    glm::vec2 hi = corners[0];
    for (const glm::vec2& p : corners) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    return {lo, hi - lo};
}

Rect union_rect(const Rect& a, const Rect& b)
{
    if (a.size.x <= 0.0f || a.size.y <= 0.0f) return b;
    if (b.size.x <= 0.0f || b.size.y <= 0.0f) return a;
    const glm::vec2 lo{std::min(a.pos.x, b.pos.x), std::min(a.pos.y, b.pos.y)};
    const glm::vec2 hi{std::max(a.pos.x + a.size.x, b.pos.x + b.size.x),
                       std::max(a.pos.y + a.size.y, b.pos.y + b.size.y)};
    return {lo, hi - lo};
}

glm::vec2 rotate_vec(glm::vec2 v, float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

float rect_scale_step(float scale)
{
    // 网格步长：屏幕上保持 24px 以上 按 1/2/5 递增
    for (const float base : {10.0f, 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f}) {
        if (base * scale >= 24.0f) return base;
    }
    return 2000.0f;
}
} // namespace

SceneView::SceneView(const scene::Scene* scene) : scene_(scene) {}

void SceneView::set_scene(const scene::Scene* scene)
{
    if (scene_ == scene) return;
    scene_ = scene;
}

void SceneView::set_canvas_size(glm::vec2 size)
{
    const glm::vec2 next{std::max(16.0f, size.x), std::max(16.0f, size.y)};
    if (canvas_ == next) return;
    canvas_ = next;
}

void SceneView::set_background(glm::vec4 color)
{
    if (background_ == color) return;
    background_ = color;
}

void SceneView::set_letterbox_color(glm::vec4 color)
{
    if (letterbox_ == color) return;
    letterbox_ = color;
}

void SceneView::fit()
{
    fitted_ = true;
    pan_ = {0.0f, 0.0f};
    notify_view_changed();
}

float SceneView::fit_scale() const
{
    const float w = std::max(1.0f, bounds_.size.x - kFitPadding * 2.0f);
    const float h = std::max(1.0f, bounds_.size.y - kFitPadding * 2.0f);
    return clamp_zoom(std::min(w / canvas_.x, h / canvas_.y));
}

float SceneView::zoom() const
{
    return fitted_ ? fit_scale() : zoom_;
}

void SceneView::set_zoom(float zoom)
{
    if (fitted_) zoom_ = fit_scale();
    fitted_ = false;
    zoom_ = clamp_zoom(zoom);
    notify_view_changed();
}

void SceneView::set_pan(glm::vec2 pan)
{
    if (fitted_) zoom_ = fit_scale();
    fitted_ = false;
    pan_ = pan;
    notify_view_changed();
}

void SceneView::zoom_by(float factor)
{
    zoom_at(bounds_.pos + bounds_.size * 0.5f, factor);
}

void SceneView::zoom_at(glm::vec2 view_pos, float factor)
{
    const glm::vec2 anchor = view_to_scene(view_pos);
    if (fitted_) zoom_ = fit_scale();
    fitted_ = false;
    zoom_ = clamp_zoom(zoom_ * factor);

    // 缩放后让 anchor 仍落在光标下：反推 pan
    const glm::vec2 size = canvas_ * zoom_;
    const glm::vec2 center = bounds_.pos + bounds_.size * 0.5f;
    pan_ = view_pos - anchor * zoom_ + size * 0.5f - center;
    notify_view_changed();
}

Rect SceneView::canvas_rect() const
{
    const float scale = zoom();
    const glm::vec2 size = canvas_ * scale;
    const glm::vec2 center =
        bounds_.pos + bounds_.size * 0.5f + (fitted_ ? glm::vec2{0.0f, 0.0f} : pan_);
    return {center - size * 0.5f, size};
}

glm::vec2 SceneView::scene_to_view(glm::vec2 scene_pos) const
{
    const Rect canvas = canvas_rect();
    return canvas.pos + scene_pos * zoom();
}

glm::vec2 SceneView::view_to_scene(glm::vec2 view_pos) const
{
    const Rect canvas = canvas_rect();
    return (view_pos - canvas.pos) / zoom();
}

glm::vec2 SceneView::measure(glm::vec2 constraints)
{
    (void)constraints;
    return clamp_size(preferred_size());
}

glm::vec2 SceneView::snap_point(glm::vec2 point) const
{
    if (snap_grid_) {
        return {std::round(point.x / grid_step_) * grid_step_,
                std::round(point.y / grid_step_) * grid_step_};
    }
    if (snap_pixel_) return {std::round(point.x), std::round(point.y)};
    return point;
}

SceneView::World SceneView::parent_world_of(scene::NodeId id) const
{
    World result;
    const scene::Scene* scene = scene_;
    if (scene == nullptr || id == scene::kInvalidNode) return result;
    const scene::Node* node = scene->find(id);
    if (node == nullptr) return result;
    std::vector<scene::NodeId> chain;
    scene::NodeId cur = node->parent;
    while (cur != scene::kInvalidNode) {
        chain.push_back(cur);
        const scene::Node* ancestor = scene->find(cur);
        if (ancestor == nullptr) break;
        cur = ancestor->parent;
    }
    std::reverse(chain.begin(), chain.end());
    World world;
    for (const scene::NodeId ancestor_id : chain) {
        const scene::Node* ancestor = scene->find(ancestor_id);
        if (ancestor != nullptr) world = child_world(*ancestor, world);
    }
    return world;
}

std::vector<scene::NodeId> SceneView::ordered_children(const scene::Node& node) const
{
    std::vector<scene::NodeId> ids = node.children;
    if (scene_ == nullptr) return ids;
    std::stable_sort(ids.begin(), ids.end(), [this](scene::NodeId a, scene::NodeId b) {
        const scene::Node* na = scene_->find(a);
        const scene::Node* nb = scene_->find(b);
        const int la = na != nullptr ? na->layer : 0;
        const int lb = nb != nullptr ? nb->layer : 0;
        return la < lb;
    });
    return ids;
}

bool SceneView::handle_positions(std::vector<glm::vec2>& out) const
{
    out.clear();
    if (scene_ == nullptr || selected_ids_.size() != 1) return false;
    const scene::NodeId id = selected_ids_.front();
    const scene::Node* node = scene_->find(id);
    if (node == nullptr || node->type == scene::NodeType::Camera || id == scene_->root()) {
        return false;
    }
    const World parent = parent_world_of(id);
    const World world = child_world(*node, parent);
    glm::vec2 center_world{0.0f, 0.0f};
    glm::vec2 axis_x{1.0f, 0.0f};
    glm::vec2 axis_y{0.0f, 1.0f};
    float half_x = 0.0f;
    float half_y = 0.0f;
    if (node->type == scene::NodeType::Shape || node->type == scene::NodeType::Image) {
        const glm::vec2 half = node->size * world.scale * 0.5f;
        center_world = world.pos + half;
        axis_x = rotate_vec({1.0f, 0.0f}, world.rotation);
        axis_y = rotate_vec({0.0f, 1.0f}, world.rotation);
        half_x = half.x;
        half_y = half.y;
    } else {
        const Rect bounds = world_bounds(id, parent);
        if (bounds.size.x <= 0.0f || bounds.size.y <= 0.0f) return false;
        center_world = bounds.pos + bounds.size * 0.5f;
        half_x = bounds.size.x * 0.5f;
        half_y = bounds.size.y * 0.5f;
    }
    auto corner = [&](float sx, float sy) {
        return scene_to_view(center_world + axis_x * (half_x * sx) + axis_y * (half_y * sy));
    };
    out = {corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, 1),
           corner(0, -1), corner(1, 0), corner(0, 1), corner(-1, 0)};
    const glm::vec2 center_view = scene_to_view(center_world);
    const glm::vec2 top_view = out[4];
    glm::vec2 dir = top_view - center_view;
    const float len = glm::length(dir);
    if (len > 0.001f) dir /= len;
    else dir = {0.0f, -1.0f};
    out.push_back(top_view + dir * 26.0f);
    return true;
}

int SceneView::handle_at(glm::vec2 view_pos) const
{
    std::vector<glm::vec2> handles;
    if (!handle_positions(handles)) return -1;
    for (int i = 0; i < static_cast<int>(handles.size()); ++i) {
        if (glm::distance(handles[static_cast<std::size_t>(i)], view_pos) <= 8.0f) return i;
    }
    return -1;
}

void SceneView::emit_selection(std::vector<scene::NodeId> ids)
{
    selected_ids_ = ids;
    selection_ = ids.empty() ? scene::kInvalidNode : ids.back();
    if (on_select_many_) {
        on_select_many_(ids);
    } else if (on_pick_) {
        on_pick_(selection_);
    }
}

void SceneView::begin_drag(glm::vec2 view_pos, DragMode mode, int handle)
{
    drag_mode_ = mode;
    drag_handle_ = handle;
    press_scene_ = view_to_scene(view_pos);
    drag_nodes_.clear();
    last_drag_edits_.clear();
    transform_started_ = false;
    if (scene_ == nullptr) return;
    for (const scene::NodeId id : selected_ids_) {
        const scene::Node* node = scene_->find(id);
        if (node == nullptr) continue;
        drag_nodes_.push_back(DragNode{id, node->transform.position, node->size,
                                       node->transform.rotation, node->locked});
    }
    if (mode == DragMode::Rotate && !drag_nodes_.empty()) {
        const DragNode& item = drag_nodes_.front();
        const scene::NodeId id = item.id;
        const scene::Node* node = scene_->find(id);
        if (node == nullptr) return;
        const World parent = parent_world_of(id);
        const World world = child_world(*node, parent);
        const glm::vec2 half = node->size * world.scale * 0.5f;
        rotate_center_scene_ = world.pos + half;
        const glm::vec2 d = press_scene_ - rotate_center_scene_;
        rotate_start_angle_ = std::atan2(d.y, d.x);
    }
}

void SceneView::emit_drag_preview(glm::vec2 view_pos)
{
    last_drag_edits_.clear();
    if (scene_ == nullptr || drag_nodes_.empty()) return;
    if (!transform_started_) {
        transform_started_ = true;
        if (on_transform_begin_) on_transform_begin_();
    }
    const glm::vec2 scene_pos = view_to_scene(view_pos);
    const glm::vec2 scene_delta = scene_pos - press_scene_;
    if (drag_mode_ == DragMode::Move) {
        const DragNode* primary = nullptr;
        for (const DragNode& item : drag_nodes_) {
            if (!item.locked) {
                primary = &item;
                break;
            }
        }
        if (primary == nullptr) return;
        const World primary_parent = parent_world_of(primary->id);
        glm::vec2 primary_local = rotate_vec(scene_delta, -primary_parent.rotation);
        if (std::fabs(primary_parent.scale.x) > 1.0e-5f) primary_local.x /= primary_parent.scale.x;
        if (std::fabs(primary_parent.scale.y) > 1.0e-5f) primary_local.y /= primary_parent.scale.y;
        const glm::vec2 target_primary = snap_point(primary->position + primary_local);
        const glm::vec2 snapped_local = target_primary - primary->position;
        const glm::vec2 world_delta = rotate_vec(
            {snapped_local.x * primary_parent.scale.x, snapped_local.y * primary_parent.scale.y},
            primary_parent.rotation);
        for (const DragNode& item : drag_nodes_) {
            if (item.locked) continue;
            const World parent = parent_world_of(item.id);
            glm::vec2 local = rotate_vec(world_delta, -parent.rotation);
            if (std::fabs(parent.scale.x) > 1.0e-5f) local.x /= parent.scale.x;
            if (std::fabs(parent.scale.y) > 1.0e-5f) local.y /= parent.scale.y;
            CanvasNodeEdit edit;
            edit.node = item.id;
            edit.position = item.position + local;
            last_drag_edits_.push_back(std::move(edit));
        }
    } else if (drag_mode_ == DragMode::Resize) {
        const DragNode& item = drag_nodes_.front();
        const scene::Node* node = scene_->find(item.id);
        if (node == nullptr || (node->type != scene::NodeType::Shape
                                && node->type != scene::NodeType::Image)) {
            return;
        }
        const int handle = std::clamp(drag_handle_, 0, 7);
        const World parent = parent_world_of(item.id);
        const World world = child_world(*node, parent);
        const glm::vec2 axis_x = rotate_vec({1.0f, 0.0f}, world.rotation);
        const glm::vec2 axis_y = rotate_vec({0.0f, 1.0f}, world.rotation);
        float local_dx = glm::dot(scene_delta, axis_x);
        float local_dy = glm::dot(scene_delta, axis_y);
        if (std::fabs(world.scale.x) > 1.0e-5f) local_dx /= world.scale.x;
        if (std::fabs(world.scale.y) > 1.0e-5f) local_dy /= world.scale.y;
        const float sx = (handle == 0 || handle == 3 || handle == 7) ? -1.0f
            : (handle == 1 || handle == 2 || handle == 5) ? 1.0f : 0.0f;
        const float sy = (handle == 0 || handle == 1 || handle == 4) ? -1.0f
            : (handle == 2 || handle == 3 || handle == 6) ? 1.0f : 0.0f;
        glm::vec2 next_size = item.size;
        if (sx != 0.0f) next_size.x = std::max(4.0f, item.size.x + sx * local_dx);
        if (sy != 0.0f) next_size.y = std::max(4.0f, item.size.y + sy * local_dy);
        if (snap_grid_) {
            next_size.x = std::max(4.0f, std::round(next_size.x / grid_step_) * grid_step_);
            next_size.y = std::max(4.0f, std::round(next_size.y / grid_step_) * grid_step_);
        } else if (snap_pixel_) {
            next_size.x = std::max(4.0f, std::round(next_size.x));
            next_size.y = std::max(4.0f, std::round(next_size.y));
        }
        glm::vec2 world_shift{0.0f, 0.0f};
        if (sx < 0.0f) world_shift += axis_x * (-(next_size.x - item.size.x) * world.scale.x);
        if (sy < 0.0f) world_shift += axis_y * (-(next_size.y - item.size.y) * world.scale.y);
        glm::vec2 local_shift = rotate_vec(world_shift, -parent.rotation);
        if (std::fabs(parent.scale.x) > 1.0e-5f) local_shift.x /= parent.scale.x;
        if (std::fabs(parent.scale.y) > 1.0e-5f) local_shift.y /= parent.scale.y;
        CanvasNodeEdit edit;
        edit.node = item.id;
        edit.size = next_size;
        edit.position = item.position + local_shift;
        last_drag_edits_.push_back(std::move(edit));
    } else if (drag_mode_ == DragMode::Rotate) {
        const DragNode& item = drag_nodes_.front();
        const glm::vec2 d = scene_pos - rotate_center_scene_;
        const float angle = std::atan2(d.y, d.x);
        float rotation = item.rotation + (angle - rotate_start_angle_);
        if (snap_grid_) {
            constexpr float kStep = 3.14159265358979323846f / 12.0f;
            rotation = std::round(rotation / kStep) * kStep;
        }
        CanvasNodeEdit edit;
        edit.node = item.id;
        edit.rotation = rotation;
        last_drag_edits_.push_back(std::move(edit));
    }
    if (on_transform_preview_) on_transform_preview_(last_drag_edits_);
}

SceneView::World SceneView::child_world(const scene::Node& node, const World& parent) const
{
    World world;
    world.scale = parent.scale * node.transform.scale;
    const glm::vec2 local = node.transform.position * parent.scale;
    const float c = std::cos(parent.rotation);
    const float s = std::sin(parent.rotation);
    world.pos = {parent.pos.x + local.x * c - local.y * s,
                 parent.pos.y + local.x * s + local.y * c};
    world.rotation = parent.rotation + node.transform.rotation;
    return world;
}

Rect SceneView::world_bounds(scene::NodeId id, const World& parent) const
{
    const scene::Node* node = scene_ != nullptr ? scene_->find(id) : nullptr;
    if (node == nullptr || !node->visible) return {{0.0f, 0.0f}, {0.0f, 0.0f}};

    const World world = child_world(*node, parent);
    Rect result{{0.0f, 0.0f}, {0.0f, 0.0f}};

    if (node->type == scene::NodeType::Shape || node->type == scene::NodeType::Image) {
        result = rotated_aabb(world.pos, node->size * world.scale, world.rotation);
    } else if (node->type == scene::NodeType::Text) {
        const float size = node->text_size * world.scale.y;
        glm::vec2 extent{static_cast<float>(node->text.size()) * size * 0.5f, size};
        if (auto* atlas = font_atlas(); atlas != nullptr && !node->text.empty()) {
            extent = atlas->measure(node->text, size);
        }
        result = rotated_aabb(world.pos, extent, world.rotation);
    }

    for (const scene::NodeId child : node->children) {
        result = union_rect(result, world_bounds(child, world));
    }
    return result;
}

scene::NodeId SceneView::hit_node(scene::NodeId id, const World& parent,
                                  glm::vec2 scene_pos) const
{
    const scene::Node* node = scene_ != nullptr ? scene_->find(id) : nullptr;
    if (node == nullptr || !node->visible) return scene::kInvalidNode;

    const World world = child_world(*node, parent);

    // 子节点后绘制 → 先命中；locked 节点不可在画布上直接选中
    const std::vector<scene::NodeId> children = ordered_children(*node);
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        const scene::NodeId hit = hit_node(*it, world, scene_pos);
        if (hit != scene::kInvalidNode) return hit;
    }

    if (node->type == scene::NodeType::Group || node->type == scene::NodeType::Camera
        || node->locked) {
        return scene::kInvalidNode;
    }
    const Rect bounds = world_bounds(id, parent);
    return bounds.contains(scene_pos) ? id : scene::kInvalidNode;
}

scene::NodeId SceneView::node_at(glm::vec2 view_pos) const
{
    if (scene_ == nullptr) return scene::kInvalidNode;
    const scene::NodeId root = scene_->root();
    if (root == scene::kInvalidNode) return scene::kInvalidNode;
    return hit_node(root, World{}, view_to_scene(view_pos));
}

void SceneView::notify_view_changed()
{
    if (on_view_changed_) on_view_changed_();
}

void SceneView::draw_node(graphics::DrawList& list, scene::NodeId id, const World& parent) const
{
    const scene::Node* node = scene_->find(id);
    if (node == nullptr || !node->visible) return;

    const World world = child_world(*node, parent);
    const float scale = zoom();
    const glm::vec2 screen = scene_to_view(world.pos);

    switch (node->type) {
        case scene::NodeType::Shape: {
            const glm::vec2 size = node->size * world.scale * scale;
            if (node->ellipse) {
                // 椭圆暂不参与旋转（M6.2 只保证矩形）
                graphics::draw_rounded_rect(list, {screen.x, screen.y, size.x, size.y},
                                              std::min(size.x, size.y) * 0.5f, node->color);
            } else if (std::fabs(world.rotation) < 1.0e-4f) {
                graphics::draw_rect(list, {screen.x, screen.y, size.x, size.y}, node->color);
            } else {
                append_rotated_rect(list, screen, size, world.rotation, node->color);
            }
            break;
        }
        case scene::NodeType::Text: {
            if (auto* atlas = font_atlas(); atlas != nullptr && !node->text.empty()) {
                const float size = node->text_size * world.scale.y * scale;
                atlas->append_text(list, screen.x, screen.y, size, node->text, node->color,
                                   {bounds_.pos.x, bounds_.pos.y, bounds_.pos.x + bounds_.size.x,
                                    bounds_.pos.y + bounds_.size.y});
            }
            break;
        }
        case scene::NodeType::Image: {
            const glm::vec2 size = node->size * world.scale * scale;
            const bool rotated = std::fabs(world.rotation) >= 1.0e-4f;
            if (node->texture_id == 0) {
                if (rotated) {
                    append_rotated_rect(list, screen, size, world.rotation, node->color);
                } else {
                    graphics::draw_rect(list, {screen.x, screen.y, size.x, size.y}, node->color);
                }
                break;
            }

            // node->texture_id 就是纹理句柄（世代 + 槽号）
            const graphics::TextureHandle texture = node->texture_id;
            const glm::vec4 uv{0.0f, 0.0f, 1.0f, 1.0f};
            if (rotated) {
                append_rotated_quad(list, screen, size, world.rotation, node->color, texture, uv);
            } else {
                graphics::draw_sprite(list, texture, {screen.x, screen.y, size.x, size.y}, node->color, uv,
                                 graphics::TextureUsage::Picture);
            }
            break;
        }
        case scene::NodeType::Camera:
        case scene::NodeType::Group:
            break;
    }

    for (const scene::NodeId child : ordered_children(*node)) draw_node(list, child, world);
}

void SceneView::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    if (scene_ == nullptr) return;

    const auto& theme = ui_theme();
    const Rect view = bounds_;
    list.push_clip({view.pos.x, view.pos.y, view.size.x, view.size.y});

    // letterbox 与画布
    const glm::vec4 letterbox = letterbox_.a > 0.0f ? letterbox_ : theme.window_bg;
    graphics::draw_rect(list, {view.pos.x, view.pos.y, view.size.x, view.size.y}, letterbox);

    const Rect canvas = canvas_rect();
    if (background_.a > 0.0f) {
        graphics::draw_rect(list, {canvas.pos.x, canvas.pos.y, canvas.size.x, canvas.size.y}, background_);
    }

    const float scale = zoom();

    if (show_grid_) {
        const float step = rect_scale_step(scale) * scale;
        const glm::vec4 minor{theme.panel_border.r, theme.panel_border.g,
                              theme.panel_border.b, 0.14f};
        const glm::vec4 major{theme.panel_border.r, theme.panel_border.g,
                              theme.panel_border.b, 0.36f};
        list.push_clip({canvas.pos.x, canvas.pos.y, canvas.size.x, canvas.size.y});
        // 次网格：只在步长足够大时画 避免密网噪声
        if (step >= 16.0f) {
            const float half = step * 0.5f;
            for (float x = canvas.pos.x + half; x <= canvas.pos.x + canvas.size.x + 0.5f; x += step) {
                graphics::draw_rect(list, {x, canvas.pos.y, 1.0f, canvas.size.y}, minor);
            }
            for (float y = canvas.pos.y + half; y <= canvas.pos.y + canvas.size.y + 0.5f; y += step) {
                graphics::draw_rect(list, {canvas.pos.x, y, canvas.size.x, 1.0f}, minor);
            }
        }
        for (float x = canvas.pos.x; x <= canvas.pos.x + canvas.size.x + 0.5f; x += step) {
            graphics::draw_rect(list, {x, canvas.pos.y, 1.0f, canvas.size.y}, major);
        }
        for (float y = canvas.pos.y; y <= canvas.pos.y + canvas.size.y + 0.5f; y += step) {
            graphics::draw_rect(list, {canvas.pos.x, y, canvas.size.x, 1.0f}, major);
        }
        list.pop_clip();
    }

    if (scene_ != nullptr && scene_->root() != scene::kInvalidNode) {
        draw_node(list, scene_->root(), World{});
    }

    if (show_safe_area_) {
        const float mx = canvas.size.x * 0.1f;
        const float my = canvas.size.y * 0.1f;
        const glm::vec4 color{theme.accent.r, theme.accent.g, theme.accent.b, 0.5f};
        const Rect safe{{canvas.pos.x + mx, canvas.pos.y + my},
                        {canvas.size.x - mx * 2.0f, canvas.size.y - my * 2.0f}};
        graphics::draw_rect(list, {safe.pos.x, safe.pos.y, safe.size.x, 1.0f}, color);
        graphics::draw_rect(list, {safe.pos.x, safe.pos.y + safe.size.y - 1.0f, safe.size.x, 1.0f}, color);
        graphics::draw_rect(list, {safe.pos.x, safe.pos.y, 1.0f, safe.size.y}, color);
        graphics::draw_rect(list, {safe.pos.x + safe.size.x - 1.0f, safe.pos.y, 1.0f, safe.size.y}, color);
    }

    // 画布边框
    const glm::vec4 border{theme.panel_border.r, theme.panel_border.g, theme.panel_border.b, 0.8f};
    graphics::draw_rect(list, {canvas.pos.x, canvas.pos.y, canvas.size.x, 1.0f}, border);
    graphics::draw_rect(list, {canvas.pos.x, canvas.pos.y + canvas.size.y - 1.0f, canvas.size.x, 1.0f}, border);
    graphics::draw_rect(list, {canvas.pos.x, canvas.pos.y, 1.0f, canvas.size.y}, border);
    graphics::draw_rect(list, {canvas.pos.x + canvas.size.x - 1.0f, canvas.pos.y, 1.0f, canvas.size.y}, border);

    // 多选轮廓
    const glm::vec4 select_color = theme.accent;
    for (const scene::NodeId id : selected_ids_) {
        const scene::Node* node = scene_ != nullptr ? scene_->find(id) : nullptr;
        if (node == nullptr) continue;
        const Rect world = world_bounds(id, parent_world_of(id));
        if (world.size.x <= 0.0f || world.size.y <= 0.0f) continue;
        const glm::vec2 top_left = scene_to_view(world.pos);
        const glm::vec2 size = world.size * scale;
        graphics::draw_rect(list, {top_left.x - 1.0f, top_left.y - 1.0f, size.x + 2.0f, 1.0f}, select_color);
        graphics::draw_rect(list, {top_left.x - 1.0f, top_left.y + size.y, size.x + 2.0f, 1.0f}, select_color);
        graphics::draw_rect(list, {top_left.x - 1.0f, top_left.y, 1.0f, size.y}, select_color);
        graphics::draw_rect(list, {top_left.x + size.x, top_left.y, 1.0f, size.y}, select_color);
    }

    // 选中控制点：深色填充 + accent 描边（替代白块） 旋转手柄用同语言圆点
    const glm::vec4 handle_fill = theme.elevated;
    std::vector<glm::vec2> handles;
    if (handle_positions(handles)) {
        if (handles.size() >= 9) {
            graphics::draw_line(list, handles[4], handles[8],
                                with_alpha(select_color, 0.7f), 1.0f);
            graphics::draw_circle(list, handles[8], 4.5f, handle_fill);
            graphics::draw_ring(list, handles[8], 4.5f, select_color, 1.5f);
        }
        for (std::size_t i = 0; i < handles.size() && i < 8; ++i) {
            const glm::vec2 p = handles[i];
            graphics::draw_rect(list, {p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f}, handle_fill);
            graphics::draw_rect(list, {p.x - 4.0f, p.y - 4.0f, 8.0f, 1.0f}, select_color);
            graphics::draw_rect(list, {p.x - 4.0f, p.y + 3.0f, 8.0f, 1.0f}, select_color);
            graphics::draw_rect(list, {p.x - 4.0f, p.y - 4.0f, 1.0f, 8.0f}, select_color);
            graphics::draw_rect(list, {p.x + 3.0f, p.y - 4.0f, 1.0f, 8.0f}, select_color);
        }
    }
    if (drag_mode_ == DragMode::Marquee) {
        const float x0 = std::min(marquee_start_view_.x, marquee_end_view_.x);
        const float x1 = std::max(marquee_start_view_.x, marquee_end_view_.x);
        const float y0 = std::min(marquee_start_view_.y, marquee_end_view_.y);
        const float y1 = std::max(marquee_start_view_.y, marquee_end_view_.y);
        graphics::draw_rect(list, {x0, y0, x1 - x0, y1 - y0},
                            glm::vec4{select_color.r, select_color.g, select_color.b, 0.12f});
        graphics::draw_rect(list, {x0, y0, x1 - x0, 1.0f}, select_color);
        graphics::draw_rect(list, {x0, y1 - 1.0f, x1 - x0, 1.0f}, select_color);
        graphics::draw_rect(list, {x0, y0, 1.0f, y1 - y0}, select_color);
        graphics::draw_rect(list, {x1 - 1.0f, y0, 1.0f, y1 - y0}, select_color);
    }

    list.pop_clip();
}

bool SceneView::on_mouse_down(glm::vec2 pos, int button)
{
    if (!bounds_.contains(pos)) return false;

    if (button == 2) {
        panning_ = true;
        pan_grab_ = pos;
        pan_start_ = pan_;
        if (fitted_) zoom_ = fit_scale();
        fitted_ = false;
        return true;
    }
    if (button != 0) return false;
    pressing_ = true;
    moved_ = false;
    press_pos_ = pos;
    drag_mode_ = DragMode::None;
    last_drag_edits_.clear();

    const bool extend = context() != nullptr
        && (event::has_modifier(context()->modifiers, event::Modifier::Shift)
            || event::has_modifier(context()->modifiers, event::Modifier::Control));

    const int handle = handle_at(pos);
    if (handle >= 0 && selected_ids_.size() == 1) {
        const scene::Node* node = scene_ != nullptr ? scene_->find(selected_ids_.front()) : nullptr;
        if (node != nullptr && !node->locked) {
            if (handle == 8) {
                begin_drag(pos, DragMode::Rotate, handle);
                return true;
            }
            if (node->type == scene::NodeType::Shape || node->type == scene::NodeType::Image) {
                begin_drag(pos, DragMode::Resize, handle);
                return true;
            }
        }
    }

    const scene::NodeId hit = node_at(pos);
    if (hit != scene::kInvalidNode) {
        const scene::Node* node = scene_->find(hit);
        std::vector<scene::NodeId> next = selected_ids_;
        if (extend) {
            const auto it = std::find(next.begin(), next.end(), hit);
            if (it != next.end()) next.erase(it);
            else next.push_back(hit);
            emit_selection(next);
        } else if (std::find(next.begin(), next.end(), hit) == next.end()) {
            emit_selection({hit});
        }
        if (node != nullptr && !node->locked
            && std::find(selected_ids_.begin(), selected_ids_.end(), hit) != selected_ids_.end()) {
            begin_drag(pos, DragMode::Move, -1);
        }
        return true;
    }

    marquee_extend_ = extend;
    marquee_base_selection_ = selected_ids_;
    if (!extend) {
        marquee_base_selection_.clear();
        emit_selection({});
    }
    drag_mode_ = DragMode::Marquee;
    marquee_start_view_ = pos;
    marquee_end_view_ = pos;
    marquee_start_scene_ = view_to_scene(pos);
    return true;
}

bool SceneView::on_mouse_move(glm::vec2 pos)
{
    if (panning_) {
        pan_ = pan_start_ + (pos - pan_grab_);
        fitted_ = false;
        notify_view_changed();
        return true;
    }
    if (pressing_ && glm::distance(pos, press_pos_) > 3.0f) moved_ = true;
    if (drag_mode_ == DragMode::Marquee) {
        marquee_end_view_ = pos;
        return true;
    }
    if (drag_mode_ != DragMode::None && glm::distance(pos, press_pos_) > 2.0f) {
        emit_drag_preview(pos);
        return true;
    }
    return false;
}

bool SceneView::on_mouse_up(glm::vec2 pos, int button)
{
    if (panning_ && button == 2) {
        panning_ = false;
        return true;
    }
    if (button != 0) return false;
    if (drag_mode_ == DragMode::Marquee) {
        marquee_end_view_ = pos;
        const glm::vec2 a = marquee_start_scene_;
        const glm::vec2 b = view_to_scene(pos);
        const Rect marquee{{std::min(a.x, b.x), std::min(a.y, b.y)},
                           {std::fabs(b.x - a.x), std::fabs(b.y - a.y)}};
        std::vector<scene::NodeId> result = marquee_extend_ ? marquee_base_selection_
                                                           : std::vector<scene::NodeId>{};
        if (scene_ != nullptr && marquee.size.x > 0.0f && marquee.size.y > 0.0f) {
            scene_->for_each([&](const scene::Node& node) {
                if (node.id == scene_->root() || !node.visible) return;
                const Rect bounds = world_bounds(node.id, parent_world_of(node.id));
                if (bounds.size.x <= 0.0f || bounds.size.y <= 0.0f) return;
                const bool overlap = bounds.pos.x <= marquee.pos.x + marquee.size.x
                    && bounds.pos.x + bounds.size.x >= marquee.pos.x
                    && bounds.pos.y <= marquee.pos.y + marquee.size.y
                    && bounds.pos.y + bounds.size.y >= marquee.pos.y;
                if (overlap && std::find(result.begin(), result.end(), node.id) == result.end()) {
                    result.push_back(node.id);
                }
            });
        }
        drag_mode_ = DragMode::None;
        emit_selection(std::move(result));
        pressing_ = false;
        return true;
    }
    if (drag_mode_ == DragMode::Move || drag_mode_ == DragMode::Resize
        || drag_mode_ == DragMode::Rotate) {
        if (transform_started_) emit_drag_preview(pos);
        const std::vector<CanvasNodeEdit> edits = last_drag_edits_;
        const bool started = transform_started_;
        drag_mode_ = DragMode::None;
        drag_nodes_.clear();
        last_drag_edits_.clear();
        transform_started_ = false;
        pressing_ = false;
        if (started && on_transform_end_) on_transform_end_(edits);
        return true;
    }
    if (pressing_) {
        pressing_ = false;
        return true;
    }
    return false;
}

bool SceneView::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds_.contains(pos)) return false;
    if (std::fabs(delta.y) < 1.0e-4f) return false;
    zoom_at(pos, std::pow(1.15f, delta.y));
    return true;
}

bool SceneView::on_right_click(glm::vec2 pos)
{
    if (!on_context_menu_ || !bounds_.contains(pos)) return false;
    // 右键先选中命中的节点（与场景树一致：菜单动作必须有明确对象）
    const scene::NodeId id = node_at(pos);
    if (id != scene::kInvalidNode) emit_selection({id});
    on_context_menu_(id, pos);
    return true;
}

bool SceneView::on_double_click(glm::vec2 pos, int button)
{
    if (button != 0 || !bounds_.contains(pos)) return false;
    fit();
    return true;
}

CursorShape SceneView::cursor_at(glm::vec2 pos) const
{
    const int handle = handle_at(pos);
    if (handle >= 0) {
        if (handle == 8) return CursorShape::Arrow;
        if (handle == 4 || handle == 6) return CursorShape::ResizeNS;
        if (handle == 5 || handle == 7) return CursorShape::ResizeEW;
        if (handle == 0 || handle == 2) return CursorShape::ResizeNWSE;
        return CursorShape::ResizeNESW;
    }
    if (node_at(pos) != scene::kInvalidNode) return CursorShape::Arrow;
    return CursorShape::Arrow;
}
} // namespace xel::ui
