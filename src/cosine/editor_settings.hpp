#pragma once

#include "ui/style/theme.hpp"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace xel::editor
{
// 编辑器设置：内存态 + settings_io 持久化（用户配置目录）。
struct EditorSettings
{
    // 默认圆角主题（P5 起不再用直角经典样式）。
    bool rounded_style = true;
    bool light_theme = false;
    float ui_text_size = 16.0f;
    // 0 = keyboard only, 1 = always, 2 = never
    int focus_policy = 1;
    // 0 = compact, 1 = normal, 2 = spacious
    int density = 1;
    // 0 = off, 1 = 120 ms, 2 = 240 ms, 3 = custom
    int transition = 1;
    float transition_custom_ms = 120.0f;
    // 0 = smooth, 1 = fast, 2 = line
    int scroll_mode = 0;
    // 文字坐标是否对齐到整像素。
    bool pixel_snap = true;

    bool show_ruler = true;

    std::string export_directory;
    // 最近打开的项目（最多 8 条，最新在前）。
    std::vector<std::string> recent_files;

    // 面板布局（关闭时写回）。
    float tree_width = 280.0f;
    float property_width = 380.0f;
    float timeline_ratio = 0.28f;
};
} // namespace xel::editor
