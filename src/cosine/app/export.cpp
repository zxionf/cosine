#include "export.hpp"

#include "backend/render_backend.hpp"
#include "graphics/frame_buffer.hpp"
#include "model/evaluation.hpp"
#include "platform/png_writer.hpp"
#include "ui/system/uicontext.hpp"
#include "ui/style/theme.hpp"
#include "views/scene_view.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>

namespace xel::editor
{
namespace
{
struct FrameSize
{
    std::uint32_t width = 1;
    std::uint32_t height = 1;
};

FrameSize frame_size(const model::ProjectSettings& settings)
{
    FrameSize size;
    size.width = static_cast<std::uint32_t>(
        std::clamp(settings.export_size.x, 1.0f, 8192.0f));
    size.height = static_cast<std::uint32_t>(
        std::clamp(settings.export_size.y, 1.0f, 8192.0f));
    return size;
}

// 离屏渲染一帧：画布按导出尺寸等比缩放 画布外填 export_background
// 捕获路径统一走 RenderBackend::capture_frame + FrameBuffer 格式契约
backend::CaptureOptions capture_options(const model::ProjectSettings& settings,
                                         const FrameSize& size, float time)
{
    backend::CaptureOptions options;
    options.width = size.width;
    options.height = size.height;
    options.pixel_scale = 1.0f;
    options.time_seconds = time;
    options.clear_color = settings.export_background;
    return options;
}

graphics::FrameBuffer render_frame(backend::RenderBackend& gfx, const model::Project& project,
                                   float time)
{
    ui::UIContext context;
    context.font_atlas = &gfx.font_atlas();
    context.set_theme(ui::Theme::dark());

    // 基础场景不变 在派生副本上求值 渲染与属性面板共用同一套 evaluate_scene
    scene::Scene evaluated = model::evaluate_scene(project.scene, project.timeline, time);
    ui::SceneView view(&evaluated);
    view.set_context(&context);

    const FrameSize size = frame_size(project.settings);
    view.set_canvas_size(project.settings.canvas);
    view.set_background(project.settings.background);
    view.set_letterbox_color(project.settings.export_background);
    view.arrange({{0.0f, 0.0f}, {static_cast<float>(size.width), static_cast<float>(size.height)}});
    const float zoom = std::min(static_cast<float>(size.width) / project.settings.canvas.x,
                                static_cast<float>(size.height) / project.settings.canvas.y);
    view.set_zoom(zoom);

    return gfx.capture_frame(view, capture_options(project.settings, size, time));
}

// 导出期间固定 1:1 像素比例 结束后恢复
struct ScaleGuard
{
    backend::RenderBackend& gfx;
    float saved = 1.0f;
    explicit ScaleGuard(backend::RenderBackend& backend) : gfx(backend), saved(backend.scale())
    {
        gfx.set_scale(1.0f);
    }
    ~ScaleGuard() { gfx.set_scale(saved); }
};
} // namespace

graphics::FrameBuffer render_project_frame(backend::RenderBackend& gfx, const model::Project& project,
                                           float time, std::uint32_t width, std::uint32_t height,
                                           glm::vec4 clear_color, glm::vec4 background)
{
    if (width == 0 || height == 0) return {};
    ScaleGuard guard(gfx);
    ui::UIContext context;
    context.font_atlas = &gfx.font_atlas();
    context.set_theme(ui::Theme::dark());
    scene::Scene evaluated = model::evaluate_scene(project.scene, project.timeline, time);
    ui::SceneView view(&evaluated);
    view.set_context(&context);
    view.set_canvas_size(project.settings.canvas);
    view.set_background(background);
    view.set_letterbox_color(clear_color);
    view.arrange({{0.0f, 0.0f}, {static_cast<float>(width), static_cast<float>(height)}});
    const float zoom = std::min(static_cast<float>(width) / project.settings.canvas.x,
                                static_cast<float>(height) / project.settings.canvas.y);
    view.set_zoom(zoom);
    backend::CaptureOptions options;
    options.width = width;
    options.height = height;
    options.pixel_scale = 1.0f;
    options.time_seconds = time;
    options.clear_color = clear_color;
    return gfx.capture_frame(view, options);
}

bool export_png(backend::RenderBackend& gfx, const model::Project& project, const std::string& path,
                std::string* error)
{
    if (path.empty()) {
        if (error) *error = "empty export path";
        return false;
    }

    ScaleGuard guard(gfx);
    const float time = project.timeline.time();
    const graphics::FrameBuffer frame = render_frame(gfx, project, time);
    if (!frame.valid()) {
        if (error) *error = "offscreen render failed";
        return false;
    }

    if (!backend::write_png(path, frame)) {
        if (error) *error = "write PNG failed: " + path;
        return false;
    }
    return true;
}

bool export_sequence(backend::RenderBackend& gfx, const model::Project& project,
                     const std::string& directory, const std::string& base_name,
                     std::uint32_t* frames, std::string* error)
{
    std::error_code ec;
    const std::filesystem::path dir(directory.empty() ? "." : directory);
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        if (error) *error = "cannot create export directory: " + dir.string();
        return false;
    }

    const std::uint32_t fps = std::clamp(project.settings.export_fps, 1u, 240u);
    const float duration = project.timeline.duration();
    const std::uint32_t count = std::max(1u, static_cast<std::uint32_t>(
                                           std::ceil(duration * static_cast<float>(fps))));

    ScaleGuard guard(gfx);
    const std::string base = base_name.empty() ? "frame" : base_name;

    for (std::uint32_t i = 0; i < count; ++i) {
        const float time = std::min(duration, static_cast<float>(i) / static_cast<float>(fps));
        const graphics::FrameBuffer frame = render_frame(gfx, project, time);
        if (!frame.valid()) {
            if (error) *error = "offscreen render failed at frame " + std::to_string(i);
            return false;
        }

        const std::filesystem::path path = dir / std::format("{}_{:04}.png", base, i);
        if (!backend::write_png(path.string(), frame)) {
            if (error) *error = "write PNG failed: " + path.string();
            return false;
        }
    }

    if (frames) *frames = count;
    return true;
}
} // namespace xel::editor
