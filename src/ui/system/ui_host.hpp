#pragma once

#include "ui/input/cursor.hpp"

#include <glm/vec2.hpp>

#include <functional>

namespace xel::ui
{
// IME 平台能力：是否开启输入法 以及把候选窗锚到焦点控件的 caret 区域
struct ImeHost
{
    std::function<void(bool)> set_active;
    std::function<void(glm::vec2, glm::vec2)> set_cursor_area;
};

// 宿主注入点：UISystem 只认识这些回调 平台细节（窗口、光标、IME）
// 全部留在 app/backend 层 这样 ui/system 不依赖 backend 也不再轮询窗口尺寸
struct UiHost
{
    // 空回调 = 不改光标（无窗口的纯逻辑测试）
    std::function<void(CursorShape)> set_cursor;
    ImeHost ime;
};
} // namespace xel::ui
