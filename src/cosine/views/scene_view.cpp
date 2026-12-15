#include "scene_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"
#include "graphics/shapes/sprite.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"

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

float rect_scale_step(float scale)
{
    // 网格步长：屏幕上保持 24px 以上 按 1/2/5 递增
    for (const float base : {10.0f, 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f}) {
        if (base * scale >= 24.0f) return base;
    }
    return 2000.0f;
}
} // namespace

SceneView::SceneView(scene::Scene* scene) : scene_(scene) {}

void SceneView::set_scene(scene::Scene* scene)
{
    scene_ = scene;
    mark_layout_dirty();
}

void SceneView::set_canvas_size(glm::vec2 size)
{
    canvas_ = {std::max(16.0f, size.x), std::max(16.0f, size.y)};
    mark_layout_dirty();
}

void SceneView::set_background(glm::vec4 color)
{
    background_ = color;
    mark_layout_dirty();
}

void SceneView::set_letterbox_color(glm::vec4 color)
{
    letterbox_ = color;
    mark_layout_dirty();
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

    // 子节点后绘制 → 先命中
    for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
        const scene::NodeId hit = hit_node(*it, world, scene_pos);
        if (hit != scene::kInvalidNode) return hit;
    }

    if (node->type == scene::NodeType::Group || node->type == scene::NodeType::Camera) {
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
    mark_layout_dirty();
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
                graphics::append_rounded_rect(list, {screen.x, screen.y, size.x, size.y},
                                              std::min(size.x, size.y) * 0.5f, node->color);
            } else if (std::fabs(world.rotation) < 1.0e-4f) {
                graphics::Rectangle{screen.x, screen.y, size.x, size.y, node->color}
                    .append_to(list);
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
                    graphics::Rectangle{screen.x, screen.y, size.x, size.y, node->color}
                        .append_to(list);
                }
                break;
            }

            // node->texture_id 就是纹理句柄（世代 + 槽号）
            const graphics::TextureHandle texture = node->texture_id;
            const glm::vec4 uv{0.0f, 0.0f, 1.0f, 1.0f};
            if (rotated) {
                append_rotated_quad(list, screen, size, world.rotation, node->color, texture, uv);
            } else {
                graphics::Sprite{screen.x, screen.y, size.x, size.y, texture, node->color, uv}
                    .append_to(list);
            }
            break;
        }
        case scene::NodeType::Camera:
        case scene::NodeType::Group:
            break;
    }

    for (const scene::NodeId child : node->children) draw_node(list, child, world);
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
    graphics::Rectangle{view.pos.x, view.pos.y, view.size.x, view.size.y, letterbox}
        .append_to(list);

    const Rect canvas = canvas_rect();
    if (background_.a > 0.0f) {
        graphics::Rectangle{canvas.pos.x, canvas.pos.y, canvas.size.x, canvas.size.y, background_}
            .append_to(list);
    }

    const float scale = zoom();

    if (show_grid_) {
        const float step = rect_scale_step(scale) * scale;
        const glm::vec4 color{theme.panel_border.r, theme.panel_border.g, theme.panel_border.b, 0.35f};
        list.push_clip({canvas.pos.x, canvas.pos.y, canvas.size.x, canvas.size.y});
        for (float x = canvas.pos.x; x <= canvas.pos.x + canvas.size.x + 0.5f; x += step) {
            graphics::Rectangle{x, canvas.pos.y, 1.0f, canvas.size.y, color}.append_to(list);
        }
        for (float y = canvas.pos.y; y <= canvas.pos.y + canvas.size.y + 0.5f; y += step) {
            graphics::Rectangle{canvas.pos.x, y, canvas.size.x, 1.0f, color}.append_to(list);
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
        graphics::Rectangle{safe.pos.x, safe.pos.y, safe.size.x, 1.0f, color}.append_to(list);
        graphics::Rectangle{safe.pos.x, safe.pos.y + safe.size.y - 1.0f, safe.size.x, 1.0f, color}
            .append_to(list);
        graphics::Rectangle{safe.pos.x, safe.pos.y, 1.0f, safe.size.y, color}.append_to(list);
        graphics::Rectangle{safe.pos.x + safe.size.x - 1.0f, safe.pos.y, 1.0f, safe.size.y, color}
            .append_to(list);
    }

    // 画布边框
    const glm::vec4 border{theme.panel_border.r, theme.panel_border.g, theme.panel_border.b, 0.8f};
    graphics::Rectangle{canvas.pos.x, canvas.pos.y, canvas.size.x, 1.0f, border}.append_to(list);
    graphics::Rectangle{canvas.pos.x, canvas.pos.y + canvas.size.y - 1.0f, canvas.size.x, 1.0f,
                        border}
        .append_to(list);
    graphics::Rectangle{canvas.pos.x, canvas.pos.y, 1.0f, canvas.size.y, border}.append_to(list);
    graphics::Rectangle{canvas.pos.x + canvas.size.x - 1.0f, canvas.pos.y, 1.0f, canvas.size.y,
                        border}
        .append_to(list);

    // 选区轮廓
    if (selection_ != scene::kInvalidNode) {
        const Rect world = world_bounds(selection_, World{});
        if (world.size.x > 0.0f && world.size.y > 0.0f) {
            const glm::vec2 top_left = scene_to_view(world.pos);
            const glm::vec2 size = world.size * scale;
            const glm::vec4 color = theme.accent;
            graphics::Rectangle{top_left.x - 1.0f, top_left.y - 1.0f, size.x + 2.0f, 1.0f, color}
                .append_to(list);
            graphics::Rectangle{top_left.x - 1.0f, top_left.y + size.y, size.x + 2.0f, 1.0f, color}
                .append_to(list);
            graphics::Rectangle{top_left.x - 1.0f, top_left.y, 1.0f, size.y, color}.append_to(list);
            graphics::Rectangle{top_left.x + size.x, top_left.y, 1.0f, size.y, color}
                .append_to(list);
        }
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
    if (button == 0) {
        pressing_ = true;
        moved_ = false;
        press_pos_ = pos;
        return true;
    }
    return false;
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
    return false;
}

bool SceneView::on_mouse_up(glm::vec2 pos, int button)
{
    if (panning_ && button == 2) {
        panning_ = false;
        return true;
    }
    if (pressing_ && button == 0) {
        pressing_ = false;
        if (!moved_ && on_pick_) on_pick_(node_at(pos));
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
    if (id != scene::kInvalidNode) {
        selection_ = id;
        if (on_pick_) on_pick_(id);
    }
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
    (void)pos;
    return CursorShape::Arrow;
}
} // namespace xel::ui
