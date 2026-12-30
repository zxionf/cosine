#pragma once

#include "graphics/frame_buffer.hpp"
#include "model/project.hpp"

#include <cstdint>
#include <string>

namespace xel::backend
{
class RenderBackend;
}

namespace xel::editor
{
// 把项目渲染成 PNG：静帧（当前时间）或整段帧序列
bool export_png(backend::RenderBackend& gfx, const model::Project& project, const std::string& path,
                std::string* error = nullptr);

bool export_sequence(backend::RenderBackend& gfx, const model::Project& project,
                     const std::string& directory, const std::string& base_name,
                     std::uint32_t* frames = nullptr, std::string* error = nullptr);

// 单帧离屏渲染：尺寸/背景可覆盖项目设置 供编辑器导出 UI 与视频逐帧使用
graphics::FrameBuffer render_project_frame(backend::RenderBackend& gfx, const model::Project& project,
                                           float time, std::uint32_t width, std::uint32_t height,
                                           glm::vec4 clear_color, glm::vec4 background);
} // namespace xel::editor
