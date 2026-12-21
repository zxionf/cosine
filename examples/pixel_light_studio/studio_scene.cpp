#include "studio_scene.hpp"

#include "graphics/color.hpp"
#include "graphics/shapes/line.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xstudio
{
namespace
{
constexpr float kHudSize = 13.0f;
constexpr float kHudMargin = 12.0f;
constexpr float kMinZoom = 0.35f;
constexpr float kMaxZoom = 64.0f;
constexpr float kFitZoom = 0.72f;

const char* kHelp =
    "左键贴块 右键擦除 中键拖动平移 滚轮缩放 1-4 昼夜 Tab 预设 D 显示 F/S 开关 G 场景 R 复位";
} // namespace

void StudioScene::set_assets(std::uint32_t quad_mesh, std::uint32_t albedo_slot,
                            std::uint32_t masks_slot, std::uint32_t masks_nowater_slot,
                            std::uint32_t lights_slot, int light_count, int world_width,
                            int world_height)
{
    quad_mesh_ = quad_mesh;
    albedo_slot_ = albedo_slot;
    masks_slot_ = masks_slot;
    masks_nowater_slot_ = masks_nowater_slot;
    lights_slot_ = lights_slot;
    light_count_ = light_count;
    world_width_ = std::max(world_width, 16);
    world_height_ = std::max(world_height, 16);
}

void StudioScene::set_view(glm::vec2 origin, glm::vec2 size, glm::vec2 logical_viewport)
{
    view_origin_ = origin;
    view_size_ = {std::max(size.x, 1.0f), std::max(size.y, 1.0f)};
    viewport_ = logical_viewport;
    clamp_view();
}

glm::vec2 StudioScene::screen_to_world(glm::vec2 screen) const
{
    const glm::vec2 rect_center = view_origin_ + view_size_ * 0.5f;
    return center_ + (screen - rect_center) / std::max(zoom_, 0.001f);
}

glm::vec2 StudioScene::world_to_screen(glm::vec2 world) const
{
    const glm::vec2 rect_center = view_origin_ + view_size_ * 0.5f;
    return rect_center + (world - center_) * zoom_;
}

void StudioScene::begin_drag(glm::vec2 pos)
{
    dragging_ = true;
    drag_start_ = pos;
    drag_center_ = center_;
}

void StudioScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    center_ = drag_center_ - (pos - drag_start_) / std::max(zoom_, 0.01f);
    clamp_view();
}

void StudioScene::pan_screen(glm::vec2 delta)
{
    center_ += delta / std::max(zoom_, 0.01f);
    clamp_view();
}

void StudioScene::zoom_at(glm::vec2 pos, float steps)
{
    if (std::fabs(steps) < 1.0e-4f) return;
    const glm::vec2 rect_center = view_origin_ + view_size_ * 0.5f;
    const float before = zoom_;
    const float after = std::clamp(before * std::pow(1.2f, steps), kMinZoom, kMaxZoom);
    if (after == before) return;
    const glm::vec2 world_before = center_ + (pos - rect_center) / before;
    zoom_ = after;
    center_ = world_before - (pos - rect_center) / after;
    clamp_view();
}

void StudioScene::reset_view()
{
    dragging_ = false;
    center_ = {static_cast<float>(world_width_) * 0.5f,
               static_cast<float>(world_height_) * 0.5f};
    const float fit_w = std::max(view_size_.x, 1.0f) / static_cast<float>(world_width_);
    const float fit_h = std::max(view_size_.y, 1.0f) / static_cast<float>(world_height_);
    zoom_ = std::clamp(std::min(fit_w, fit_h) * 0.94f, kMinZoom, kMaxZoom);
    clamp_view();
}

void StudioScene::clamp_view()
{
    const glm::vec2 size{std::max(view_size_.x, 1.0f), std::max(view_size_.y, 1.0f)};
    const float half_w = size.x / (2.0f * zoom_);
    const float half_h = size.y / (2.0f * zoom_);
    if (half_w * 2.0f >= static_cast<float>(world_width_)) {
        center_.x = static_cast<float>(world_width_) * 0.5f;
    } else {
        center_.x = std::clamp(center_.x, half_w, static_cast<float>(world_width_) - half_w);
    }
    if (half_h * 2.0f >= static_cast<float>(world_height_)) {
        center_.y = static_cast<float>(world_height_) * 0.5f;
    } else {
        center_.y = std::clamp(center_.y, half_h, static_cast<float>(world_height_) - half_h);
    }
}

xel::graphics::Scene3D StudioScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    const float width = std::max(view_size_.x, 1.0f);
    const float height = std::max(view_size_.y, 1.0f);

    graphics::Light2DPush push;
    push.rect = glm::vec4(view_origin_.x, view_origin_.y, width, height);
    push.viewport = glm::vec4(std::max(viewport_.x, 1.0f), std::max(viewport_.y, 1.0f), time_,
                              static_cast<float>(config_.display));
    push.camera = glm::vec4(center_, zoom_, config_.exposure);
    const glm::vec2 sun_dir = sun_direction(config_);
    const bool shadows_on = toggles_.shadows && config_.shadows;
    push.sun = glm::vec4(sun_dir.x, sun_dir.y, sun_tan_elevation(config_),
                         shadows_on ? std::max(config_.softness, 0.001f) : -1.0f);
    const float sun_intensity = toggles_.sun ? config_.sun_intensity : 0.0f;
    push.sun_color = glm::vec4(config_.sun_color, sun_intensity);
    const glm::vec3 ambient =
        config_.ambient_color * (toggles_.ambient ? config_.ambient_intensity : 0.0f);
    push.ambient = glm::vec4(ambient, toggles_.fog ? config_.fog_density : 0.0f);
    const glm::vec2 wind_dir = glm::normalize(glm::vec2{0.82f, 0.34f});
    const glm::vec2 wind = wind_dir * config_.wind_speed;
    push.atmos = glm::vec4(wind.x, wind.y, config_.fog_scale,
                           toggles_.fireflies ? config_.night : 0.0f);

    const int albedo_slot = static_cast<int>(albedo_slot_) & 255;
    const int masks_slot =
        static_cast<int>(toggles_.water ? masks_slot_ : masks_nowater_slot_) & 255;
    const int lights_slot = static_cast<int>(lights_slot_) & 255;
    const int shadow_slot = static_cast<int>(shadow_slot_) & 255;
    const int normal_slot = static_cast<int>(normal_slot_) & 255;
    const int light_count = std::clamp(light_count_, 0, 63);
    const int world_w = std::clamp(world_width_, 1, 2047);
    const int world_h = std::clamp(world_height_, 1, 2047);
    const float light_intensity = toggles_.lights ? config_.light_intensity : 0.0f;
    const int light_q =
        std::clamp(static_cast<int>(std::lround(light_intensity / 3.0f * 255.0f)), 0, 255);
    const float sway = toggles_.veg
                           ? config_.veg_sway *
                                 std::clamp(config_.wind_speed / 8.0f, 0.0f, 1.5f)
                           : 0.0f;
    const int sway_q = std::clamp(static_cast<int>(std::lround(sway / 3.0f * 255.0f)), 0, 255);
    push.tex = glm::vec4(static_cast<float>(albedo_slot | (masks_slot << 8)),
                         static_cast<float>(lights_slot | (light_count << 8) | (shadow_slot << 14)),
                         static_cast<float>(world_w | (world_h << 11)),
                         static_cast<float>(light_q | (sway_q << 8) | (normal_slot << 16)));
    scene.light2ds.push_back(graphics::Light2DDraw{.mesh = quad_mesh_, .push = push});
    return scene;
}

void StudioScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid() || view_size_.x <= 1.0f || view_size_.y <= 1.0f) {
        return;
    }
    const glm::vec4 color = srgb_to_linear({0.86f, 0.90f, 0.96f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.64f, 0.70f, 0.78f, 1.0f});
    const float line = atlas_->line_height(kHudSize);
    const float x = view_origin_.x + kHudMargin;
    const float y = view_origin_.y + kHudMargin;

    char buffer[320];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   %s   %s", static_cast<double>(fps_),
                  status_.c_str(), preset_name(config_.preset));
    atlas_->append_text(list, x, y, kHudSize, buffer, color);
    std::snprintf(buffer, sizeof(buffer),
                  "view %s   zoom %.2f   sun az %.0f el %.0f   fog %.2f   exp %.2f",
                  display_name(config_.display), static_cast<double>(zoom_),
                  static_cast<double>(config_.sun_azimuth),
                  static_cast<double>(config_.sun_elevation),
                  static_cast<double>(config_.fog_density),
                  static_cast<double>(config_.exposure));
    atlas_->append_text(list, x, y + line * 1.45f, kHudSize, buffer, dim);
    std::snprintf(buffer, sizeof(buffer), "sun %d shd %d amb %d wat %d lgt %d fog %d veg %d fly %d",
                  toggles_.sun ? 1 : 0, toggles_.shadows ? 1 : 0, toggles_.ambient ? 1 : 0,
                  toggles_.water ? 1 : 0, toggles_.lights ? 1 : 0, toggles_.fog ? 1 : 0,
                  toggles_.veg ? 1 : 0, toggles_.fireflies ? 1 : 0);
    atlas_->append_text(list, x, y + line * 2.9f, kHudSize, buffer, dim);
    atlas_->append_text(list, x, view_origin_.y + view_size_.y - kHudMargin - line, kHudSize,
                        kHelp, dim);
}

void StudioScene::append_to(xel::graphics::DrawList& list) const
{
    if (selection_visible_) {
        const glm::vec2 a = world_to_screen(selection_pos_);
        const glm::vec2 b = world_to_screen(selection_pos_ + selection_size_);
        const glm::vec4 color{1.0f, 0.82f, 0.25f, 1.0f};
        const xel::graphics::Line top{a.x, a.y, b.x, a.y, 2.0f, color};
        const xel::graphics::Line bottom{a.x, b.y, b.x, b.y, 2.0f, color};
        const xel::graphics::Line left{a.x, a.y, a.x, b.y, 2.0f, color};
        const xel::graphics::Line right{b.x, a.y, b.x, b.y, 2.0f, color};
        top.append_to(list);
        bottom.append_to(list);
        left.append_to(list);
        right.append_to(list);
    }
    if (brush_visible_) {
        const glm::vec2 a = world_to_screen(brush_pos_);
        const glm::vec2 b = world_to_screen(brush_pos_ + brush_size_);
        const glm::vec4 color{0.5f, 0.9f, 1.0f, 0.9f};
        const xel::graphics::Line top{a.x, a.y, b.x, a.y, 1.5f, color};
        const xel::graphics::Line bottom{a.x, b.y, b.x, b.y, 1.5f, color};
        const xel::graphics::Line left{a.x, a.y, a.x, b.y, 1.5f, color};
        const xel::graphics::Line right{b.x, a.y, b.x, b.y, 1.5f, color};
        top.append_to(list);
        bottom.append_to(list);
        left.append_to(list);
        right.append_to(list);
    }
    if (!config_.hud) return;
    draw_hud(list);
}
} // namespace xstudio
