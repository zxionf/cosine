#pragma once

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
} // namespace xel::editor
