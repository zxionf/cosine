#include "map_scene.hpp"

#include "graphics/color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xstudio
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;
constexpr float kPanSpeed = 380.0f;
constexpr float kMinZoom = 0.65f;
constexpr float kMaxZoom = 4.0f;

const char* kHelp =
    "drag / arrows pan   wheel zoom   1..4 preset   Tab next preset   "
    "D display   F fog   S shadows   H hud   R reset   Esc quit";
} // namespace

void MapScene::set_assets(std::uint32_t quad_mesh, std::uint32_t albedo_slot,
                           std::uint32_t masks_slot, int world_width, int world_height)
{
    quad_mesh_ = quad_mesh;
    albedo_slot_ = albedo_slot;
    masks_slot_ = masks_slot;
    world_width_ = world_width;
    world_height_ = world_height;
}

void MapScene::set_viewport(glm::vec2 size, float panel_width)
{
    viewport_ = size;
    panel_width_ = panel_width;
    clamp_view();
}

void MapScene::begin_drag(glm::vec2 pos)
{
    dragging_ = true;
    drag_start_ = pos;
    drag_center_ = center_;
}

void MapScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    center_ = drag_center_ - (pos - drag_start_) / std::max(zoom_, 0.01f);
    clamp_view();
}

void MapScene::pan_screen(glm::vec2 delta)
{
    center_ += delta / std::max(zoom_, 0.01f);
    clamp_view();
}

void MapScene::zoom_at(glm::vec2 pos, float steps)
{
    if (std::fabs(steps) < 1.0e-4f) return;
    const float left_width = std::max(viewport_.x - panel_width_, 1.0f);
    const glm::vec2 rect_center{left_width * 0.5f, viewport_.y * 0.5f};
    const float before = zoom_;
    const float after = std::clamp(before * std::pow(1.15f, steps), kMinZoom, kMaxZoom);
    if (after == before) return;
    const glm::vec2 world_before = center_ + (pos - rect_center) / before;
    zoom_ = after;
    center_ = world_before - (pos - rect_center) / after;
    clamp_view();
}

void MapScene::reset_view()
{
    center_ = {640.0f, 500.0f};
    zoom_ = 0.92f;
    dragging_ = false;
    clamp_view();
}

void MapScene::clamp_view()
{
    const float left_width = std::max(viewport_.x - panel_width_, 1.0f);
    const float height = std::max(viewport_.y, 1.0f);
    const float half_w = left_width / (2.0f * zoom_);
    const float half_h = height / (2.0f * zoom_);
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

xel::graphics::Scene3D MapScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    const float left_width = std::max(viewport_.x - panel_width_, 1.0f);
    const float height = std::max(viewport_.y, 1.0f);

    graphics::Light2DPush push;
    push.rect = glm::vec4(0.0f, 0.0f, left_width, height);
    push.viewport = glm::vec4(viewport_.x, viewport_.y, time_, static_cast<float>(config_.display));
    push.camera = glm::vec4(center_, zoom_, config_.exposure);
    const glm::vec2 sun_dir = sun_direction(config_);
    push.sun = glm::vec4(sun_dir.x, sun_dir.y, sun_tan_elevation(config_),
                         config_.shadows ? std::max(config_.softness, 0.001f) : -1.0f);
    push.sun_color = glm::vec4(config_.sun_color, config_.sun_intensity);
    push.ambient = glm::vec4(config_.ambient_color * config_.ambient_intensity,
                             config_.fog ? config_.fog_density : 0.0f);
    const glm::vec2 wind_dir = glm::normalize(glm::vec2{0.82f, 0.34f});
    const glm::vec2 wind = wind_dir * config_.wind_speed;
    push.atmos = glm::vec4(wind.x, wind.y, config_.fog_scale, config_.night);
    // push 只有 128 字节 所以把槽号 / 世界尺寸 / 灯光参数量化打包进四个 uint24 浮点数
    const int albedo_slot = static_cast<int>(albedo_slot_) & 255;
    const int masks_slot = static_cast<int>(masks_slot_) & 255;
    const int lights_slot = static_cast<int>(lights_slot_) & 255;
    const int shadow_slot = static_cast<int>(shadow_slot_) & 255;
    const int normal_slot = static_cast<int>(normal_slot_) & 255;
    const int light_count = std::clamp(light_count_, 0, 63);
    const int world_w = std::clamp(world_width_, 1, 2047);
    const int world_h = std::clamp(world_height_, 1, 2047);
    const int light_q = std::clamp(static_cast<int>(std::lround(config_.light_intensity / 3.0f * 255.0f)), 0, 255);
    const float sway = config_.veg_sway * std::clamp(config_.wind_speed / 8.0f, 0.0f, 1.5f);
    const int sway_q = std::clamp(static_cast<int>(std::lround(sway / 3.0f * 255.0f)), 0, 255);
    push.tex = glm::vec4(static_cast<float>(albedo_slot | (masks_slot << 8)),
                         static_cast<float>(lights_slot | (light_count << 8) | (shadow_slot << 14)),
                         static_cast<float>(world_w | (world_h << 11)),
                         static_cast<float>(light_q | (sway_q << 8) | (normal_slot << 16)));
    scene.light2ds.push_back(graphics::Light2DDraw{.mesh = quad_mesh_, .push = push});
    return scene;
}

void MapScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;
    const glm::vec4 color = srgb_to_linear({0.86f, 0.90f, 0.96f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.58f, 0.64f, 0.72f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   %s   %s", static_cast<double>(fps_),
                  preset_name(config_.preset), preset_hint(config_.preset));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);
    std::snprintf(buffer, sizeof(buffer), "view %s   zoom %.2f   sun az %.0f el %.0f   "
                  "fog %.2f   exp %.2f",
                  display_name(config_.display), static_cast<double>(zoom_),
                  static_cast<double>(config_.sun_azimuth),
                  static_cast<double>(config_.sun_elevation),
                  static_cast<double>(config_.fog_density),
                  static_cast<double>(config_.exposure));
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);
    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void MapScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (config_.hud) draw_hud(list);
}
} // namespace xstudio
