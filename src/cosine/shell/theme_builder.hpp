#pragma once

#include "editor_settings.hpp"
#include "ui/style/theme.hpp"

namespace xel::editor
{
// settings → Theme 的纯函数：主题派生只在这里定义一次。
ui::Theme build_theme(const EditorSettings& settings);
} // namespace xel::editor
