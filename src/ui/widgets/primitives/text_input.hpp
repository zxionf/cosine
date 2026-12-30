#pragma once

#include "graphics/shapes.hpp"

#include "ui/style/theme.hpp"
#include "ui/paint/painters.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/node.hpp"
#include "ui/system/uicontext.hpp"
#include "graphics/text/font_atlas.hpp"
#include "core/utf8.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <cstddef>
#include <utility>

namespace xel::ui
{
class TextInput : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::TextField; }
    explicit TextInput(std::string text = {}, float preferred_width = 220.0f)
        : text_{std::move(text)}, preferred_width_{preferred_width}
    {
        cursor_ = text_.size();
        anchor_ = cursor_;
    }

    // 程序化设置默认不触发 on_change notify_change=true 时才当作一次编辑通知
    void set_text(std::string text, bool notify_change = false)
    {
        text_ = std::move(text);
        preedit_.clear();
        cursor_ = text_.size();
        anchor_ = cursor_;
        scroll_v_.jump_to(0.0f);
        if (notify_change) {
            notify();
        } else {
            mark_layout_dirty();
        }
    }

    const std::string& text() const { return text_; }
    // IME 组合中文本（UTF-8）；空表示未组合
    const std::string& preedit() const { return preedit_; }
    bool composing() const { return !preedit_.empty(); }
    void cancel_preedit()
    {
        if (preedit_.empty()) return;
        preedit_.clear();
        mark_layout_dirty();
        update_ime_cursor_area();
    }
    void set_on_change(std::function<void(const std::string&)> handler) { handler_ = std::move(handler); }

    // 多行模式：Enter 换行、Up/Down 跨行、Home/End 行内跳转
    void set_multiline(bool multiline)
    {
        multiline_ = multiline;
        if (!multiline_) {
            // 切回单行时把换行折叠成空格 避免出现无法导航的隐藏行
            std::replace(text_.begin(), text_.end(), '\n', ' ');
            cursor_ = std::min(cursor_, text_.size());
            anchor_ = std::min(anchor_, text_.size());
            scroll_v_.jump_to(0.0f);
        }
        mark_layout_dirty();
    }
    bool multiline() const { return multiline_; }

    // 多行模式的高度上限（0 表示不限 按行数增长）
    void set_preferred_size(glm::vec2 size)
    {
        preferred_width_ = size.x;
        max_height_ = size.y;
        mark_layout_dirty();
    }
    void set_max_height(float height)
    {
        max_height_ = height;
        mark_layout_dirty();
    }

    std::size_t cursor() const { return cursor_; }
    std::size_t selection_begin() const { return std::min(cursor_, anchor_); }
    std::size_t selection_end() const { return std::max(cursor_, anchor_); }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        (void)constraints;
        const auto& t = ui_theme();
        if (!multiline_) return {preferred_width_, t.control_height};

        const float line = line_height();
        const float content = static_cast<float>(line_count()) * line;
        float height = content + t.padding * 2.0f;
        if (max_height_ > 0.0f) height = std::min(height, max_height_);
        return {preferred_width_, std::max(height, line + t.padding * 2.0f)};
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        sync_scroll_range();
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();
        const float font_size = t.text_size;
        const float pad = t.padding;
        const float line = line_height();

        const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        // 编辑中始终用强调色标出边框（鼠标点击进入编辑也应可见）；
        // 焦点环只在键盘操作期间叠加 两者职责不同
        const BoxStyle style = visual_style(StyleRole::Input, input.state(is_focused()));
        const float radius = corner_radius(style.radius);
        // 框 + 边框 + 焦点环走绘制部件
        paint::box_with_focus(list, Rect{{bounds.x, bounds.y}, {bounds.z, bounds.w}}, style, radius,
                              ui_theme(), focus_visible());

        list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});

        if (!multiline_) {
            draw_single_line(list, font_size, pad, line);
        } else {
            draw_multi_line(list, font_size, pad, line);
        }

        list.pop_clip();
    }

    bool focusable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int) override
    {
        if (!is_enabled()) return false;
        cursor_ = index_from_point(pos);
        anchor_ = cursor_;
        input.dragging = true;
        mark_layout_dirty();
        update_ime_cursor_area();
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (!input.dragging) return false;
        if (multiline_) {
            // 多行拖选：指针越过上下边界时按行滚动 让选区跟随光标
            sync_scroll_range();
            const auto& t = ui_theme();
            const float pad = t.padding;
            const float line = line_height();
            const float top = bounds_.pos.y + pad;
            const float bottom = bounds_.pos.y + std::max(pad, bounds_.size.y - pad);
            float offset = scroll_v_.offset();
            if (pos.y < top) {
                offset -= std::min(line * 2.0f, (top - pos.y) + line * 0.5f);
            } else if (pos.y > bottom) {
                offset += std::min(line * 2.0f, (pos.y - bottom) + line * 0.5f);
            }
            scroll_v_.jump_to(offset);
        }
        cursor_ = index_from_point(pos);
        mark_layout_dirty();
        ensure_cursor_visible(static_cast<float>(line_of(cursor_)), line_height());
        update_ime_cursor_area();
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        input.dragging = false;
        return true;
    }

    bool on_event(input::Event& event) override
    {
        if (event.kind == input::Event::Kind::ImePreedit) {
            if (!is_enabled()) return false;
            if (preedit_ != event.text) {
                preedit_ = event.text;
                mark_layout_dirty();
            }
            update_ime_cursor_area();
            event.consume();
            return true;
        }
        if (event.kind == input::Event::Kind::ImeCommit) {
            if (!is_enabled()) return false;
            const std::string committed = event.text;
            preedit_.clear();
            if (!committed.empty()) {
                replace_selection(committed);
            } else {
                mark_layout_dirty();
                update_ime_cursor_area();
            }
            event.consume();
            return true;
        }
        return Node::on_event(event);
    }

    void on_focus_gained() override
    {
        preedit_.clear();
        Node::on_focus_gained();
        sync_ime_active();
        update_ime_cursor_area();
    }

    void on_focus_lost() override
    {
        preedit_.clear();
        input.dragging = false;
        Node::on_focus_lost();
        mark_layout_dirty();
        update_ime_cursor_area();
        sync_ime_active();
    }

    void set_enabled(bool enabled) override
    {
        if (is_enabled() == enabled) return;
        Node::set_enabled(enabled);
        if (!enabled) preedit_.clear();
        sync_ime_active();
    }

    bool on_char(char32_t codepoint) override
    {
        if (!is_enabled()) return false;
        if (codepoint == U'\n') {
            if (!multiline_) return false;
            replace_selection("\n");
            return true;
        }
        if (codepoint < 32 || codepoint == 0x7F) return false;
        replace_selection(graphics::utf8_encode(codepoint));
        return true;
    }

    bool on_key_down(event::KeyCode key, event::Modifier mods) override
    {
        if (!is_enabled()) return false;
        if (!preedit_.empty() && key == event::KeyCode::Escape) {
            cancel_preedit();
            return true;
        }
        if (!preedit_.empty() && key == event::KeyCode::Backspace) {
            const std::size_t previous = graphics::utf8_prev(preedit_, preedit_.size());
            preedit_.erase(previous);
            mark_layout_dirty();
            update_ime_cursor_area();
            return true;
        }

        const bool shift = event::has_modifier(mods, event::Modifier::Shift);
        const bool ctrl = event::has_modifier(mods, event::Modifier::Control);

        if (ctrl && key == event::KeyCode::A) {
            anchor_ = 0;
            cursor_ = text_.size();
            return true;
        }

        switch (key) {
            case event::KeyCode::Backspace:
                if (cursor_ != anchor_) {
                    erase_selection();
                } else if (cursor_ > 0) {
                    const std::size_t prev = graphics::utf8_prev(text_, cursor_);
                    text_.erase(prev, cursor_ - prev);
                    cursor_ = prev;
                    anchor_ = cursor_;
                    notify();
                }
                return true;
            case event::KeyCode::Delete:
                if (cursor_ != anchor_) {
                    erase_selection();
                } else if (cursor_ < text_.size()) {
                    const std::size_t next = graphics::utf8_next(text_, cursor_);
                    text_.erase(cursor_, next - cursor_);
                    notify();
                }
                return true;
            case event::KeyCode::Left:
                cursor_ = graphics::utf8_prev(text_, cursor_);
                if (!shift) anchor_ = cursor_;
                mark_layout_dirty();
                return true;
            case event::KeyCode::Right:
                cursor_ = graphics::utf8_next(text_, cursor_);
                if (!shift) anchor_ = cursor_;
                mark_layout_dirty();
                return true;
            case event::KeyCode::Up:
                if (!multiline_) return false;
                move_vertical(-1, shift);
                return true;
            case event::KeyCode::Down:
                if (!multiline_) return false;
                move_vertical(1, shift);
                return true;
            case event::KeyCode::Home:
                cursor_ = multiline_ ? line_start(line_of(cursor_)) : 0;
                if (!shift) anchor_ = cursor_;
                mark_layout_dirty();
                return true;
            case event::KeyCode::End:
                cursor_ = multiline_ ? line_end(line_of(cursor_)) : text_.size();
                if (!shift) anchor_ = cursor_;
                mark_layout_dirty();
                return true;
            case event::KeyCode::Enter:
            case event::KeyCode::KeypadEnter:
                if (!multiline_) return false;
                replace_selection("\n");
                return true;
            default:
                return false;
        }
    }


private:
    float line_height() const
    {
        const float size = ui_theme().text_size;
        if (auto* atlas = font_atlas()) return std::max(atlas->line_height(size), size);
        return size;
    }

    // ---------- 行模型 ----------
    std::size_t line_count() const
    {
        std::size_t count = 1;
        for (char ch : text_) {
            if (ch == '\n') ++count;
        }
        return count;
    }

    std::size_t line_of(std::size_t index) const
    {
        std::size_t line = 0;
        for (std::size_t i = 0; i < std::min(index, text_.size()); ++i) {
            if (text_[i] == '\n') ++line;
        }
        return line;
    }

    std::size_t line_start(std::size_t line) const
    {
        if (line == 0) return 0;
        std::size_t seen = 0;
        for (std::size_t i = 0; i < text_.size(); ++i) {
            if (text_[i] != '\n') continue;
            if (++seen == line) return i + 1;
        }
        return text_.size();
    }

    std::size_t line_end(std::size_t line) const
    {
        std::size_t current = 0;
        for (std::size_t i = 0; i < text_.size(); ++i) {
            if (text_[i] != '\n') continue;
            if (current == line) return i;
            ++current;
        }
        return text_.size();
    }

    // ---------- 宽度 ----------
    float text_width(std::size_t begin, std::size_t end, float font_size) const
    {
        if (begin >= end) return 0.0f;
        const std::string slice = text_.substr(begin, end - begin);
        if (auto* atlas = font_atlas()) return atlas->measure(slice, font_size).x;
        return graphics::FontAtlas::estimate_text_width(slice, font_size);
    }

    float prefix_width(std::size_t index, float font_size) const
    {
        const std::size_t line = line_of(index);
        return text_width(line_start(line), std::min(index, line_end(line)), font_size);
    }

    // ---------- 滚动 ----------
    float content_height() const { return static_cast<float>(line_count()) * line_height() + ui_theme().padding * 2.0f; }

    // 多行滚动：可见范围与夹取交给 ScrollState（与列表/面板同一口径）
    void sync_scroll_range()
    {
        if (!multiline_) return;
        scroll_v_.set_range(bounds_.size.y, content_height());
    }

    // 保证光标所在行完整可见：以行为单位调到目标位置
    void ensure_cursor_visible(float line, float line_h)
    {
        if (!multiline_) return;
        sync_scroll_range();
        const float pad = ui_theme().padding;
        const float top = pad + line * line_h;
        const float row = line_h;
        float target = scroll_v_.offset();
        if (top < target + pad) target = top - pad;
        else if (top + row > target + bounds_.size.y - pad) {
            target = top + row - (bounds_.size.y - pad);
        }
        scroll_v_.jump_to(target);
    }

    // ---------- 绘制 ----------
    void draw_single_line(graphics::DrawList& list, float font_size, float pad, float line) const
    {
        const auto& t = ui_theme();
        // 文字色取 Input 角色（已按 Disabled 切换）
        const BoxStyle text_style = visual_style(StyleRole::Input, input.state(is_focused()));
        auto* atlas = font_atlas();
        // 用字体行高而不是字号来垂直居中；不要再 max(pad, ...)
        // 否则行高小于可用高度时会被推到偏下的位置
        const float line_h = line_height();
        const float text_y = bounds_.pos.y + std::max(0.0f, (bounds_.size.y - line_h) * 0.5f);
        const float viewport_w = std::max(0.0f, bounds_.size.x - pad * 2.0f);
        const float cursor_px = prefix_width(cursor_, font_size);
        const float preedit_px = preedit_width(font_size);
        const float total_px = std::max(text_width(0, text_.size(), font_size), cursor_px);

        const float caret_px = cursor_px + preedit_px;
        float scroll = 0.0f;
        if (caret_px > viewport_w) scroll = caret_px - viewport_w + 1.0f;
        if (cursor_px - scroll < 0.0f) scroll = cursor_px;
        scroll = std::clamp(scroll, 0.0f, std::max(0.0f, total_px - viewport_w));
        scroll_offset_ = scroll;

        if (cursor_ != anchor_) {
            const std::size_t lo = std::min(cursor_, anchor_);
            const std::size_t hi = std::max(cursor_, anchor_);
            const float x0 = text_width(0, lo, font_size);
            const float x1 = text_width(0, hi, font_size);
            graphics::draw_rect(list, {bounds_.pos.x + pad + x0 - scroll, text_y,
                                std::max(1.0f, x1 - x0), line_h}, t.text_input_selection);
        }

        const bool composing = is_focused() && !preedit_.empty();
        if (atlas) {
            const graphics::TextClip clip{bounds_.pos.x + pad, bounds_.pos.y,
                                           bounds_.pos.x + bounds_.size.x - pad,
                                           bounds_.pos.y + bounds_.size.y};
            if (composing) {
                const std::string prefix = text_.substr(0, cursor_);
                const std::string suffix = text_.substr(cursor_);
                const float start_x = bounds_.pos.x + pad - scroll;
                if (!prefix.empty()) {
                    atlas->append_text(list, start_x, text_y, font_size, prefix, text_style.text,
                                       clip);
                }
                const float preedit_x = start_x + cursor_px;
                draw_preedit(list, preedit_x, text_y, font_size, line_h);
                if (!suffix.empty()) {
                    atlas->append_text(list, preedit_x + preedit_px, text_y, font_size, suffix,
                                       text_style.text, clip);
                }
            } else {
                atlas->append_text(list, bounds_.pos.x + pad - scroll, text_y, font_size,
                                   text_, text_style.text, clip);
            }
        }

        if (is_focused()) {
            // 光标与选区都以行盒为基准 视觉上与文字居中对齐
            const float cursor_y = text_y + (line_h - font_size) * 0.5f;
            graphics::draw_rect(list, {bounds_.pos.x + pad + cursor_px + preedit_px - scroll,
                                       cursor_y, 1.0f, font_size},
                                t.text_input_cursor);
        }
        (void)line;
    }

    void draw_multi_line(graphics::DrawList& list, float font_size, float pad, float line) const
    {
        const auto& t = ui_theme();
        const BoxStyle text_style = visual_style(StyleRole::Input, input.state(is_focused()));
        auto* atlas = font_atlas();
        const std::size_t lines = line_count();
        const std::size_t cursor_line = line_of(cursor_);
        const float cursor_x = prefix_width(cursor_, font_size);

        // 水平滚动只影响当前行 长行超出部分被裁掉
        const float viewport_w = std::max(0.0f, bounds_.size.x - pad * 2.0f);
        const float preedit_px = preedit_width(font_size);
        float hscroll = 0.0f;
        if (cursor_x + preedit_px > viewport_w) hscroll = cursor_x + preedit_px - viewport_w + 1.0f;
        hscroll = std::max(0.0f, hscroll);
        scroll_offset_ = hscroll;

        const std::size_t sel_lo = selection_begin();
        const std::size_t sel_hi = selection_end();

        for (std::size_t row = 0; row < lines; ++row) {
            const float y = bounds_.pos.y + pad + static_cast<float>(row) * line - scroll_v_.offset();
            if (y + line < bounds_.pos.y || y > bounds_.pos.y + bounds_.size.y) continue;

            const std::size_t begin = line_start(row);
            const std::size_t end = line_end(row);
            const float row_scroll = (row == cursor_line) ? hscroll : 0.0f;

            // 跨行选区：本行内的交集
            if (sel_lo != sel_hi) {
                const std::size_t lo = std::max(sel_lo, begin);
                const std::size_t hi = std::min(sel_hi, end);
                if (lo < hi) {
                    const float x0 = text_width(begin, lo, font_size);
                    const float x1 = text_width(begin, hi, font_size);
                    graphics::draw_rect(list, {bounds_.pos.x + pad + x0 - row_scroll, y,
                                        std::max(1.0f, x1 - x0), line}, t.text_input_selection);
                }
            }

            const bool composing_row = is_focused() && row == cursor_line && !preedit_.empty();
            if (atlas) {
                const graphics::TextClip clip{bounds_.pos.x, bounds_.pos.y,
                                               bounds_.pos.x + bounds_.size.x,
                                               bounds_.pos.y + bounds_.size.y};
                const float start_x = bounds_.pos.x + pad - row_scroll;
                if (composing_row) {
                    const std::string prefix = text_.substr(begin, cursor_ - begin);
                    const std::string suffix = text_.substr(cursor_, end - cursor_);
                    if (!prefix.empty()) {
                        atlas->append_text(list, start_x, y, font_size, prefix, text_style.text,
                                           clip);
                    }
                    const float preedit_x = start_x + text_width(begin, cursor_, font_size);
                    draw_preedit(list, preedit_x, y, font_size, line);
                    if (!suffix.empty()) {
                        atlas->append_text(list, preedit_x + preedit_px, y, font_size, suffix,
                                           text_style.text, clip);
                    }
                } else if (begin < end) {
                    const std::string slice = text_.substr(begin, end - begin);
                    atlas->append_text(list, start_x, y, font_size, slice, text_style.text, clip);
                }
            }

            if (is_focused() && row == cursor_line) {
                const float base_x = bounds_.pos.x + pad + cursor_x - row_scroll;
                draw_preedit(list, base_x, y, font_size, line);
                graphics::draw_rect(list, {base_x + preedit_px, y, 1.0f, line},
                                    t.text_input_cursor);
            }
        }
    }

    // ---------- 命中与导航 ----------
    std::size_t index_from_point(glm::vec2 point) const
    {
        const auto& t = ui_theme();
        const float line = line_height();
        if (!multiline_) {
            return index_from_x_single(point.x);
        }

        const float local_y = point.y - (bounds_.pos.y + t.padding) + scroll_v_.offset();
        std::size_t row = static_cast<std::size_t>(std::max(0.0f, local_y) / line);
        row = std::min(row, line_count() - 1);

        const std::size_t cursor_line = line_of(cursor_);
        const float row_scroll = (row == cursor_line) ? scroll_offset_ : 0.0f;
        const float local_x = point.x - (bounds_.pos.x + t.padding) + row_scroll;
        return index_in_line(row, local_x);
    }

    std::size_t index_from_x_single(float x) const
    {
        const auto& t = ui_theme();
        const float local_x = x - (bounds_.pos.x + t.padding) + scroll_offset_;
        return nearest_index(0, text_.size(), local_x);
    }

    std::size_t index_in_line(std::size_t row, float local_x) const
    {
        return nearest_index(line_start(row), line_end(row), local_x);
    }

    std::size_t nearest_index(std::size_t begin, std::size_t end, float local_x) const
    {
        const auto& t = ui_theme();
        std::size_t best = begin;
        float best_dist = std::numeric_limits<float>::max();
        std::size_t i = begin;
        while (true) {
            const float w = text_width(begin, i, t.text_size);
            const float dist = std::fabs(w - local_x);
            if (dist < best_dist) {
                best_dist = dist;
                best = i;
            }
            if (i >= end) break;
            i = graphics::utf8_next(text_, i);
            if (i > end) break;
        }
        return best;
    }

    void move_vertical(int delta, bool shift)
    {
        const auto& t = ui_theme();
        const std::size_t row = line_of(cursor_);
        const std::size_t last = line_count() - 1;

        // 目标行：clamp 到首/末行
        std::size_t target = row;
        if (delta < 0) target = row == 0 ? 0 : row - 1;
        if (delta > 0) target = row >= last ? last : row + 1;
        if (target == row) return;

        const float x = prefix_width(cursor_, t.text_size);
        const std::size_t new_index = index_in_line(target, x);
        cursor_ = new_index;
        if (!shift) anchor_ = cursor_;
        ensure_cursor_visible(static_cast<float>(target), line_height());
        mark_layout_dirty();
    }

    void erase_selection()
    {
        const size_t lo = std::min(cursor_, anchor_);
        const size_t hi = std::max(cursor_, anchor_);
        text_.erase(lo, hi - lo);
        cursor_ = lo;
        anchor_ = lo;
        notify();
    }

    void replace_selection(const std::string& insert)
    {
        const size_t lo = std::min(cursor_, anchor_);
        const size_t hi = std::max(cursor_, anchor_);
        text_.erase(lo, hi - lo);
        text_.insert(lo, insert);
        cursor_ = lo + insert.size();
        anchor_ = cursor_;
        preedit_.clear();
        notify();
    }

    float preedit_width(float font_size) const
    {
        if (preedit_.empty()) return 0.0f;
        if (auto* atlas = font_atlas()) return atlas->measure(preedit_, font_size).x;
        return graphics::FontAtlas::estimate_text_width(preedit_, font_size);
    }

    void draw_preedit(graphics::DrawList& list, float x, float y, float font_size,
                      float line_h) const
    {
        if (preedit_.empty()) return;
        const auto& t = ui_theme();
        if (auto* atlas = font_atlas()) {
            atlas->append_text(list, x, y, font_size, preedit_, t.accent,
                               {bounds_.pos.x, bounds_.pos.y, bounds_.pos.x + bounds_.size.x,
                                bounds_.pos.y + bounds_.size.y});
        }
        graphics::draw_rect(list, {x, y + line_h - 1.0f, std::max(1.0f, preedit_width(font_size)),
                                    1.0f}, t.accent);
    }

    void sync_ime_active()
    {
        ime_area_valid_ = false;
        if (auto* ctx = context()) {
            if (ctx->ime.set_active) ctx->ime.set_active(is_focused() && is_enabled());
        }
    }

    void update_ime_cursor_area()
    {
        auto* ctx = context();
        if (ctx == nullptr || !ctx->ime.set_cursor_area || !is_focused() || !is_enabled()) return;
        const auto& t = ui_theme();
        const float font_size = t.text_size;
        const float line = line_height();
        const float pad = t.padding;
        const float preedit_px = preedit_width(font_size);
        glm::vec2 pos{};
        if (!multiline_) {
            const float cursor_x = prefix_width(cursor_, font_size);
            const float viewport_w = std::max(0.0f, bounds_.size.x - pad * 2.0f);
            float scroll = scroll_offset_;
            if (cursor_x + preedit_px - scroll > viewport_w) {
                scroll = cursor_x + preedit_px - viewport_w + 1.0f;
            }
            pos.x = bounds_.pos.x + pad + cursor_x + preedit_px - scroll;
            pos.y = bounds_.pos.y + std::max(0.0f, (bounds_.size.y - line) * 0.5f);
        } else {
            const std::size_t row = line_of(cursor_);
            const float cursor_x = prefix_width(cursor_, font_size);
            const float viewport_w = std::max(0.0f, bounds_.size.x - pad * 2.0f);
            float hscroll = 0.0f;
            if (cursor_x + preedit_px > viewport_w) hscroll = cursor_x + preedit_px - viewport_w + 1.0f;
            pos.x = bounds_.pos.x + pad + cursor_x + preedit_px - hscroll;
            pos.y = bounds_.pos.y + pad + static_cast<float>(row) * line - scroll_v_.offset();
        }
        const glm::vec2 size{1.0f, line};
        if (ime_area_valid_ && last_ime_pos_ == pos && last_ime_size_ == size) return;
        ime_area_valid_ = true;
        last_ime_pos_ = pos;
        last_ime_size_ = size;
        ctx->ime.set_cursor_area(pos, size);
    }

    void notify()
    {
        if (handler_) handler_(text_);
        mark_layout_dirty();
        ensure_cursor_visible(static_cast<float>(line_of(cursor_)), line_height());
        update_ime_cursor_area();
    }

    std::string text_;
    std::string preedit_;
    size_t cursor_ = 0;
    size_t anchor_ = 0;
    float preferred_width_ = 220.0f;
    float max_height_ = 0.0f;
    bool multiline_ = false;
    mutable float scroll_offset_ = 0.0f;
    // 多行纵向滚动：clamp / 可见范围与其它容器同一实现
    mutable ScrollState scroll_v_{};
    glm::vec2 last_ime_pos_{0.0f, 0.0f};
    glm::vec2 last_ime_size_{0.0f, 0.0f};
    bool ime_area_valid_ = false;
    std::function<void(const std::string&)> handler_;
};
} // namespace xel::ui
