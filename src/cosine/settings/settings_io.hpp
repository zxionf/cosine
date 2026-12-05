#pragma once

#include "editor_settings.hpp"

#include <filesystem>

namespace xel::editor
{
// 用户配置路径：COSINE_CONFIG_DIR → Windows %APPDATA%/cosine → XDG → $HOME/.config/cosine。
std::filesystem::path settings_path();

// 简单的 key=value 文本格式；缺失字段保留默认值，损坏行跳过。
bool load_settings(const std::filesystem::path& path, EditorSettings& settings);
bool save_settings(const std::filesystem::path& path, const EditorSettings& settings);
} // namespace xel::editor
