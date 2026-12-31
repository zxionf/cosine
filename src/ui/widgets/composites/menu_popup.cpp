// 菜单浮层的实现 MenuScrim / MenuPopup 是独立可测的浮层控件
// 与菜单层级状态机（MenuStack）不是一类东西 所以分开文件
#include "ui/widgets/composites/menu_popup.hpp"
#include "graphics/shapes.hpp"

#include "ui/widgets/composites/menu_stack.hpp"
#include "ui/paint/glyphs.hpp"
#include "ui/paint/painters.hpp"
#include "graphics/text/font_atlas.hpp"

#include <algorithm>

namespace xel::ui
{
namespace detail
{
// ── MenuScrim：全屏遮罩 ────────────────────────────────────────────
void MenuScrim::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    graphics::draw_rect(list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y},
                        glm::vec4{0.0f, 0.0f, 0.0f, 0.05f});
}

bool MenuScrim::on_mouse_down(glm::vec2, int button)
{
    // 右键不在这里关：右键菜单允许「原地换内容重开」 由宿主在 RightClick 里决定
    if (button == 0 && dismiss_) dismiss_();
    return true;
}

bool MenuScrim::on_right_click(glm::vec2 pos)
{
    if (right_click_) {
        right_click_(pos);
        return true;
    }
    // 没接右键处理时只吐掉不关闭（菜单栏靠左键/Esc 关）
    if (dismiss_) dismiss_();
    return true;
}

bool MenuScrim::on_scroll(glm::vec2, glm::vec2)
{
    if (dismiss_) dismiss_();
    return true;
}

bool MenuScrim::on_mouse_move(glm::vec2 pos)
{
    if (hover_bar_) hover_bar_(pos);
    return true;
}

// ── MenuPopup ─────────────────────────────────────────────────────
MenuPopup::MenuPopup(MenuStack& owner, float width, float height)
    : owner_{&owner}
{
    // 尺寸由 arrange() 经 set_geometry 写入；不要设置 min/max_size
    // 否则 clamp_size 会把后续尺寸锁死在创建时的值上
    set_geometry({{0.0f, 0.0f}, {width, height}});
    set_preferred_size({width, height});
}

void MenuPopup::set_items(std::vector<MenuItem> items)
{
    items_ = std::move(items);
    hovered_ = -1;
    keyboard_highlight_ = -1;
    scroll_ = ScrollState{};
    scroll_.set_steps(row_height(), row_height());
    const glm::vec2 size = {content_width(), content_height()};
    // 自然尺寸随内容走（浮层不用 measure 协商 measure() 报这个值）：
    // 不更新 preferred 的话 root 重排会把浮层按构造期的 0 高摆放
    set_preferred_size(size);
    set_geometry({bounds().pos, size});
}

float MenuPopup::row_height() const
{
    return ui_theme().control_height;
}

glm::vec2 MenuPopup::measure_text(std::string_view text) const
{
    const auto& t = ui_theme();
    if (auto* atlas = font_atlas()) return atlas->measure(text, t.text_size);
    return {graphics::FontAtlas::estimate_text_width(text, t.text_size), t.text_size};
}

float MenuPopup::separator_height() const
{
    return 9.0f;
}

float MenuPopup::content_width() const
{
    const auto& t = ui_theme();
    float width = 160.0f;
    for (const auto& item : items_) {
        if (item.separator) continue;
        const float shortcut_w = item.shortcut.empty()
            ? 0.0f : measure_text(item.shortcut).x + t.padding * 2.0f;
        const float arrow_w = item.has_submenu() ? t.control_height * 0.5f : 0.0f;
        width = std::max(width, measure_text(item.label).x + shortcut_w + arrow_w
                                    + t.padding * 3.0f);
    }
    return width;
}

float MenuPopup::content_height() const
{
    const auto& t = ui_theme();
    float height = t.padding * 2.0f;
    for (const auto& item : items_) {
        height += item.separator ? separator_height() : row_height();
    }
    return height;
}

float MenuPopup::item_top(int index) const
{
    float y = bounds_.pos.y + ui_theme().padding - scroll_.offset();
    const int count = std::min(index, static_cast<int>(items_.size()));
    for (int i = 0; i < count; ++i) {
        y += items_[static_cast<std::size_t>(i)].separator ? separator_height() : row_height();
    }
    return y;
}

void MenuPopup::ensure_visible(int index)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    // 目标位置以未滚动的坐标计算 再交给 ScrollState 夹取
    float top = bounds_.pos.y + ui_theme().padding;
    for (int i = 0; i < index; ++i) {
        top += items_[static_cast<std::size_t>(i)].separator ? separator_height() : row_height();
    }
    const float row = items_[static_cast<std::size_t>(index)].separator
        ? separator_height()
        : row_height();
    const float pad = ui_theme().padding;
    const float view_top = bounds_.pos.y + pad;
    const float view_bottom = bounds_.pos.y + bounds_.size.y - pad;
    float target = scroll_.offset();
    if (top < view_top + target - pad) target = top - view_top + pad;
    else if (top + row > view_bottom + target) target = top + row - view_bottom;
    scroll_.jump_to(target);
}

bool MenuPopup::on_scroll(glm::vec2, glm::vec2 delta)
{
    if (scroll_.max_offset() <= 0.0f) return false;
    return scroll_.wheel(-delta.y);
}

int MenuPopup::index_at(glm::vec2 pos) const
{
    if (!bounds_.contains(pos)) return -1;
    float y = bounds_.pos.y + ui_theme().padding - scroll_.offset();
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const float row = items_[i].separator ? separator_height() : row_height();
        if (pos.y >= y && pos.y <= y + row) return items_[i].separator ? -1 : static_cast<int>(i);
        y += row;
    }
    return -1;
}

void MenuPopup::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    const auto& t = ui_theme();
    const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
    const BoxStyle surface = t.style(StyleRole::Surface, ControlState::Normal);
    const float radius = corner_radius(t.radius_medium);

    paint::shadow(list, Rect{bounds_.pos, bounds_.size}, radius, t);
    graphics::draw_rounded_rect(list, bounds, radius, t.elevated);
    if (surface.border_width > 0.0f) {
        graphics::draw_frame(list, bounds, radius, surface.border_width, t.elevated_border);
    }

    auto* atlas = font_atlas();
    float y = bounds_.pos.y + t.padding - scroll_.offset();
    const float line_h = atlas ? atlas->line_height(t.text_size) : t.text_size;
    const int highlighted_index = highlighted();

    list.push_clip(bounds);
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const float row = item.separator ? separator_height() : row_height();
        if (y + row < bounds_.pos.y || y > bounds_.pos.y + bounds_.size.y) {
            y += row;
            continue;
        }

        if (item.separator) {
            graphics::draw_rect(list, {bounds_.pos.x + t.padding, y + row * 0.5f,
                                bounds_.size.x - t.padding * 2.0f, 1.0f},
                                glm::vec4{t.panel_border.r, t.panel_border.g,
                                          t.panel_border.b, 0.65f});
            y += row;
            continue;
        }

        const bool active = static_cast<int>(i) == highlighted_index && item.enabled;
        if (active) {
            const BoxStyle style = t.style(StyleRole::MenuItem, ControlState::Hovered);
            graphics::draw_rounded_rect(list, {bounds_.pos.x + 2.0f, y, bounds_.size.x - 4.0f, row},
                                          corner_radius(style.radius), style.fill);
        }

        // 菜单项的文字色/字号统一从 MenuItem 角色取（Disabled 由角色自动切 text_disabled）
        const BoxStyle item_style = t.style(StyleRole::MenuItem,
                                            item.enabled ? ControlState::Normal : ControlState::Disabled);
        const glm::vec4 color = item_style.text;
        const float arrow_space = item.has_submenu() ? t.control_height * 0.5f : 0.0f;
        if (atlas) {
            const float text_y = y + (row - line_h) * 0.5f;
            atlas->append_text(list, bounds_.pos.x + t.padding * 2.0f, text_y,
                               item_style.text_size, item.label, color);
            if (!item.shortcut.empty()) {
                // 快捷键属于辅助信息 用 Small 档
                const float sc_size = t.text_size_of(TextSize::Small);
                const float shortcut_w = atlas->measure(item.shortcut, sc_size).x;
                const float sc_y = y + (row - atlas->line_height(sc_size)) * 0.5f;
                atlas->append_text(list,
                                   bounds_.pos.x + bounds_.size.x - t.padding * 2.0f - arrow_space - shortcut_w,
                                   sc_y, sc_size, item.shortcut,
                                   item.enabled ? t.text_muted : t.text_disabled);
            }
        }

        // 子菜单标记：右侧向三角
        if (item.has_submenu()) {
            const float ax = bounds_.pos.x + bounds_.size.x - t.padding - 4.0f;
            const float ay = y + row * 0.5f;
            paint::triangle(list, {ax, ay - 4.0f}, {ax, ay + 4.0f}, {ax + 4.0f, ay},
                      item.enabled ? t.text_muted : t.text_disabled);
        }
        y += row;
    }
    list.pop_clip();
}

bool MenuPopup::on_mouse_move(glm::vec2 pos)
{
    const int index = index_at(pos);
    if (index != hovered_) {
        hovered_ = index;
        keyboard_highlight_ = -1;
        if (owner_ != nullptr) owner_->on_popup_hover(this, index);
    }
    return true;
}

bool MenuPopup::on_click(glm::vec2 pos, int)
{
    const int index = index_at(pos);
    if (index < 0) return true;
    if (owner_ != nullptr) owner_->activate(this, index);
    return true;
}
} // namespace detail
} // namespace xel::ui
