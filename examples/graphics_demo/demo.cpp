#include "demo.hpp"

#include "platform/asset_path.hpp"
#include "events/event.hpp"
#include "events/key_code.hpp"
#include "graphics/text/sdf_atlas.hpp"
#include "xel_application.hpp"
#include "platform/png_writer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>

namespace gdemo
{
namespace
{
// 逻辑视口 = framebuffer 像素 / ui_scale 与渲染投影同一口径
glm::vec2 logical_viewport(const xel::Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}
} // namespace

Demo::Demo(xel::Application& app) : app_{&app}
{
    viewport_ = logical_viewport(app);

    if (const char* start = std::getenv("COSINE_START_PAGE")) select_page(start);
    if (const char* path = std::getenv("COSINE_EXPORT_PNG")) export_path_ = path;
    if (const char* raw = std::getenv("COSINE_EXPORT_SCALE")) {
        export_scale_ = std::max(0.25f, static_cast<float>(std::atof(raw)));
    }

    upload_demo_images();

    // 本示例默认关掉多字号光栅化：所有字号都放大基准字形（就近采样）
    // 图集不随缩放增长；要看“每档字号单独栅格化”就设 COSINE_FONT_DYNAMIC_SIZES=1 或按 D
    auto& atlas = app_->renderer().font_atlas();
    atlas.set_dynamic_sizes(false);
    if (const char* raw = std::getenv("COSINE_FONT_DYNAMIC_SIZES")) {
        atlas.set_dynamic_sizes(std::atoi(raw) != 0);
    }

    fit_view();
}

// 这一页要展示的「程序自己上传的图片」：MTSDF 图标图集进图片槽 0（槽号 2）
void Demo::upload_demo_images()
{
    graphics::SdfAtlas icons;
    const auto png = xel::backend::asset_path("sdf/ui_icons.png");
    const auto json = xel::backend::asset_path("sdf/ui_icons.json");
    std::string error;
    if (!icons.load(png.string(), json.string(), &error)) {
        std::fprintf(stderr, "graphics_demo: ui_icons not loaded (%s)\n", error.c_str());
        return;
    }

    const auto handle = app_->renderer().create_texture(
        static_cast<std::uint32_t>(icons.width()), static_cast<std::uint32_t>(icons.height()),
        icons.pixels().data(), xel::graphics::TextureFormat::Srgb,
        xel::graphics::TextureWrap::Clamp);
    if (handle != xel::graphics::kNoTexture) {
        app_->renderer().set_texture_name(handle, "ui_icons.png（MTSDF）");
    }
}

void Demo::run()
{
    app_->set_overlay(&canvas_); // 应用层 2D 内容交给引擎持有
    app_->run([this](float dt) { frame(dt); });
}

void Demo::select_page(int index)
{
    const auto& list = page_list();
    if (index < 0 || index >= static_cast<int>(list.size())) return;
    if (options_.page == index) return;

    const glm::vec2 previous = page_at(options_.page).content;
    options_.page = index;
    // 每页可以有自己的世界范围：范围变了才重新适配视口
    if (page_at(index).content != previous) fit_view();
}

void Demo::select_page(std::string_view id)
{
    select_page(page_index(id));
}

void Demo::step_page(int delta)
{
    const int count = static_cast<int>(page_list().size());
    if (count <= 0) return;
    select_page(((options_.page + delta) % count + count) % count);
}

void Demo::fit_view()
{
    camera_.fit(viewport_, page_at(options_.page).content);
    fitted_ = true;
}

void Demo::sync_viewport()
{
    const glm::vec2 viewport = logical_viewport(*app_);
    if (viewport == viewport_ || viewport.x <= 1.0f || viewport.y <= 1.0f) return;
    if (fitted_) camera_.pan_by((viewport - viewport_) * 0.5f);
    viewport_ = viewport;
}

void Demo::handle_event(const xel::event::InputEvent& event)
{
    using xel::event::InputEvent;
    using xel::event::KeyCode;

    switch (event.type) {
        case InputEvent::Type::MouseScroll:
            camera_.zoom_at(event.mouse_pos, std::exp(event.scroll_delta * 0.15f));
            break;
        case InputEvent::Type::MouseButtonDown:
            if (event.mouse_button == 0) {
                dragging_ = true;
                drag_anchor_ = event.mouse_pos;
            }
            break;
        case InputEvent::Type::MouseButtonUp:
            if (event.mouse_button == 0) dragging_ = false;
            break;
        case InputEvent::Type::MouseMove:
            if (dragging_) {
                camera_.pan_by(event.mouse_pos - drag_anchor_);
                drag_anchor_ = event.mouse_pos;
            }
            break;
        case InputEvent::Type::KeyDown:
            if (event.key >= KeyCode::Digit1 && event.key <= KeyCode::Digit9) {
                select_page(static_cast<int>(event.key) - static_cast<int>(KeyCode::Digit1));
                break;
            }
            switch (event.key) {
                case KeyCode::Left:
                    step_page(-1);
                    break;
                case KeyCode::Right:
                    step_page(1);
                    break;
                case KeyCode::Digit0:
                    fit_view();
                    break;
                case KeyCode::Equal:
                    camera_.zoom_at(viewport_ * 0.5f, 1.25f);
                    break;
                case KeyCode::Minus:
                    camera_.zoom_at(viewport_ * 0.5f, 0.8f);
                    break;
                case KeyCode::G:
                    options_.grid = !options_.grid;
                    break;
                case KeyCode::D: {
                    auto& atlas = app_->renderer().font_atlas();
                    atlas.set_dynamic_sizes(!atlas.dynamic_sizes());
                    break;
                }
                case KeyCode::H:
                    show_hud_ = !show_hud_;
                    break;
                case KeyCode::LeftBracket:
                    options_.density = std::max(4, options_.density - 2);
                    break;
                case KeyCode::RightBracket:
                    options_.density = std::min(24, options_.density + 2);
                    break;
                case KeyCode::Escape:
                    app_->request_quit();
                    break;
                default:
                    break;
            }
            break;
        default:
            break;
    }
}

void Demo::frame(float dt)
{
    time_ += dt;
    sync_viewport();
    for (const auto& event : app_->window().events()) handle_event(event);

    auto& gfx = app_->gfx();
    textures_ = gfx.texture_resources();

    canvas_.begin(&gfx.font_atlas(), camera_, viewport_);
    PageContext ctx{canvas_, options_, textures_, &gfx.font_atlas(), time_};
    draw_scene(ctx);
    if (show_hud_) {
        const auto& stats = gfx.stats();
        draw_hud(canvas_, options_,
                 HudInfo{stats.fps, stats.frame_time_ms, stats.draw.draw_calls, stats.draw.vertices,
                         app_->ui_scale()});
    }
    export_png();
}

void Demo::export_png()
{
    if (export_path_.empty() || exported_) return;
    exported_ = true;

    const float scale = app_->ui_scale() * export_scale_;
    const auto width = static_cast<std::uint32_t>(viewport_.x * scale);
    const auto height = static_cast<std::uint32_t>(viewport_.y * scale);

    auto& gfx = app_->gfx();
    gfx.set_scale(scale);
    const auto pixels = gfx.capture(canvas_, width, height);
    if (xel::backend::write_png(export_path_, width, height, pixels)) {
        std::printf("exported %s (%ux%u)\n", export_path_.c_str(), width, height);
    } else {
        std::printf("export failed: %s\n", export_path_.c_str());
    }
    app_->request_quit();
}
} // namespace gdemo
