#include "code_view.hpp"

#include "platform_io.hpp"
#include "xel_highlighter.hpp"

#include "core/utf8.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/system/uicontext.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace code_editor
{
namespace
{
constexpr std::array<std::string_view, 3> kButtonLabels = {"New", "Open", "Save"};

constexpr const char* kSampleXel =
R"XEL(// old XEL sample script
// keywords: and class else false for fun if nil or print
//           return super this true var while

class Card {
    fun init(title) {
        this.title = title;
        this.opacity = 1;
    }
}

fun ease(t) {
    return t * t;
}

var count = 0;
for (var i = 0; i < 3; i = i + 1) {
    if (i > 0 and i < 3 or false) {
        print "step " + i;
    }
}

var started = clock();
print "elapsed " + (clock() - started) + nil;
)XEL";

std::string base_name(const std::string& path)
{
    const std::size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

glm::vec4 rect_vec(const xel::ui::Rect& rect)
{
    return {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y};
}

xel::graphics::TextClip clip_of(const xel::ui::Rect& rect)
{
    return {rect.left(), rect.top(), rect.right(), rect.bottom()};
}

void fill_rect(xel::graphics::DrawList& list, const xel::ui::Rect& rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    xel::graphics::draw_rect(list, rect_vec(rect), color);
}

void frame_rect(xel::graphics::DrawList& list, const xel::ui::Rect& rect, glm::vec4 color)
{
    if (rect.size.x <= 0.0f || rect.size.y <= 0.0f) return;
    xel::graphics::ShapeStyle style = xel::graphics::pixel_style();
    style.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke = color;
    style.stroke_width = 1.0f;
    style.stroke_align = xel::graphics::StrokeAlign::Inside;
    // 半径固定 0：整个 demo 不出现任何圆角
    xel::graphics::draw_frame(list, rect_vec(rect), 0.0f, style);
}

glm::vec4 color_for(TokenKind kind, const RectPalette& p)
{
    switch (kind) {
        case TokenKind::Keyword: return p.keyword;
        case TokenKind::Builtin: return p.builtin;
        case TokenKind::String: return p.string;
        case TokenKind::Number: return p.number;
        case TokenKind::Comment: return p.comment;
        case TokenKind::Operator: return p.op;
    }
    return p.text;
}

std::size_t column_for_display(std::string_view line, std::size_t byte_col)
{
    return xel::graphics::utf8_codepoint_count(line.substr(0, byte_col)) + 1;
}
} // namespace

CodeEditor::CodeEditor()
{
    auto tab = std::make_unique<Tab>();
    tab->buffer.set_text(kSampleXel);
    tab->name = "sample.xel";
    tabs_.push_back(std::move(tab));
    active_index_ = 0;
}

CodeEditor::Tab& CodeEditor::active_tab()
{
    return *tabs_[std::min(active_index_, tabs_.size() - 1)];
}

const CodeEditor::Tab& CodeEditor::active_tab() const
{
    return *tabs_[std::min(active_index_, tabs_.size() - 1)];
}

void CodeEditor::new_tab()
{
    active_tab().scroll_x = scroll_x_;
    active_tab().scroll_y = scroll_y_;
    auto tab = std::make_unique<Tab>();
    tab->buffer.set_text("");
    tab->name = "untitled-" + std::to_string(tabs_.size() + 1) + ".xel";
    tabs_.push_back(std::move(tab));
    active_index_ = tabs_.size() - 1;
    scroll_x_ = 0.0f;
    scroll_y_ = 0.0f;
    drag_ = DragMode::None;
    pressed_button_ = -1;
    preedit_.clear();
    mark_layout_dirty();
    update_ime_cursor_area();
}

void CodeEditor::switch_tab(std::size_t index)
{
    if (index >= tabs_.size() || index == active_index_) return;
    active_tab().scroll_x = scroll_x_;
    active_tab().scroll_y = scroll_y_;
    active_index_ = index;
    scroll_x_ = active_tab().scroll_x;
    scroll_y_ = active_tab().scroll_y;
    drag_ = DragMode::None;
    pressed_button_ = -1;
    preedit_.clear();
    clamp_scroll();
    ensure_cursor_visible();
    mark_layout_dirty();
    update_ime_cursor_area();
}

void CodeEditor::close_tab(std::size_t index)
{
    if (index >= tabs_.size()) return;
    if (index == active_index_) {
        scroll_x_ = active_tab().scroll_x;
        scroll_y_ = active_tab().scroll_y;
    }
    tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(index));
    if (tabs_.empty()) {
        auto tab = std::make_unique<Tab>();
        tab->name = "untitled.xel";
        tabs_.push_back(std::move(tab));
        active_index_ = 0;
        scroll_x_ = 0.0f;
        scroll_y_ = 0.0f;
    } else if (index < active_index_) {
        --active_index_;
    } else if (index == active_index_) {
        active_index_ = std::min(index, tabs_.size() - 1);
        scroll_x_ = active_tab().scroll_x;
        scroll_y_ = active_tab().scroll_y;
    }
    preedit_.clear();
    clamp_scroll();
    ensure_cursor_visible();
    mark_layout_dirty();
    update_ime_cursor_area();
    set_status("Closed tab", false);
}

xel::ui::Rect CodeEditor::tab_rect(std::size_t index, const Layout& layout) const
{
    const RectMetrics m = rect_metrics();
    const float x = layout.tabs.left() + 4.0f +
                    static_cast<float>(index) * (m.tab_width + 2.0f);
    return {{x, layout.tabs.top() + 3.0f}, {m.tab_width, m.tab_height - 4.0f}};
}

xel::ui::Rect CodeEditor::tab_new_rect(const Layout& layout) const
{
    const RectMetrics m = rect_metrics();
    const float x = layout.tabs.left() + 4.0f +
                    static_cast<float>(tabs_.size()) * (m.tab_width + 2.0f);
    return {{x, layout.tabs.top() + 3.0f}, {28.0f, m.tab_height - 4.0f}};
}

int CodeEditor::tab_at(glm::vec2 pos, bool& on_close) const
{
    on_close = false;
    const Layout layout = compute_layout();
    for (std::size_t i = 0; i < tabs_.size(); ++i) {
        const xel::ui::Rect rect = tab_rect(i, layout);
        if (!rect.contains(pos)) continue;
        if (pos.x >= rect.right() - 22.0f) on_close = true;
        return static_cast<int>(i);
    }
    return -1;
}

void CodeEditor::set_status(std::string text, bool error)
{
    status_text_ = std::move(text);
    status_error_ = error;
}

bool CodeEditor::load_file(const std::string& path, std::string* error)
{
    for (std::size_t i = 0; i < tabs_.size(); ++i) {
        if (!tabs_[i]->path.empty() && tabs_[i]->path == path) {
            switch_tab(i);
            set_status("Opened", false);
            return true;
        }
    }
    std::string content;
    std::string read_error;
    if (!read_text_file(path, content, &read_error)) {
        if (error) *error = read_error;
        return false;
    }
    active_tab().scroll_x = scroll_x_;
    active_tab().scroll_y = scroll_y_;
    auto tab = std::make_unique<Tab>();
    tab->buffer.set_text(content);
    tab->path = path;
    tab->name = base_name(path);
    tabs_.push_back(std::move(tab));
    active_index_ = tabs_.size() - 1;
    scroll_x_ = 0.0f;
    scroll_y_ = 0.0f;
    drag_ = DragMode::None;
    pressed_button_ = -1;
    preedit_.clear();
    mark_layout_dirty();
    update_ime_cursor_area();
    set_status("Opened", false);
    return true;
}

void CodeEditor::new_file()
{
    new_tab();
    set_status("New file", false);
}

bool CodeEditor::write_to_path(const std::string& path)
{
    std::string error;
    if (!write_text_file(path, buffer().text(), &error)) {
        set_status(error, true);
        return false;
    }
    active_tab().path = path;
    active_tab().name = base_name(path);
    buffer().mark_saved();
    set_status("Saved", false);
    return true;
}

bool CodeEditor::save_current()
{
    if (active_tab().path.empty()) return save_dialog();
    return write_to_path(active_tab().path);
}

bool CodeEditor::save_dialog()
{
    std::string path;
    if (!save_text_dialog(path, active_tab().name)) {
        set_status("Save canceled", false);
        return false;
    }
    return write_to_path(path);
}

bool CodeEditor::open_dialog()
{
    std::string path;
    if (!open_text_dialog(path)) {
        set_status("Open canceled", false);
        return false;
    }
    std::string error;
    if (!load_file(path, &error)) {
        set_status(error, true);
        return false;
    }
    return true;
}

bool CodeEditor::handle_tab_key(xel::event::Modifier mods)
{
    if (!is_focused()) return false;
    if (search_open_) {
        if (replace_mode_) {
            search_field_ = (search_field_ + 1) % 2;
            update_ime_cursor_area();
        } else {
            find_next_match(xel::event::has_modifier(mods, xel::event::Modifier::Shift));
        }
        return true;
    }
    if (xel::event::has_modifier(mods, xel::event::Modifier::Control) && tabs_.size() > 1) {
        const bool shift = xel::event::has_modifier(mods, xel::event::Modifier::Shift);
        const std::size_t next = shift
            ? (active_index_ + tabs_.size() - 1) % tabs_.size()
            : (active_index_ + 1) % tabs_.size();
        switch_tab(next);
        return true;
    }
    // Shift+Tab 暂时只消费 不改变缩进
    if (xel::event::has_modifier(mods, xel::event::Modifier::Shift)) return true;
    buffer().insert_indent(4);
    ensure_cursor_visible();
    set_status({}, false);
    return true;
}

xel::ui::Rect CodeEditor::search_bar_rect(const Layout& layout) const
{
    const float width = std::clamp(layout.code.size.x - 24.0f, 200.0f, 380.0f);
    const float height = replace_mode_ ? 58.0f : 30.0f;
    return {{layout.code.right() - width - 10.0f, layout.code.top() + 10.0f}, {width, height}};
}

xel::ui::Rect CodeEditor::search_field_rect(int field, const Layout& layout) const
{
    const xel::ui::Rect bar = search_bar_rect(layout);
    return {{bar.left() + 56.0f, bar.top() + 4.0f + static_cast<float>(field) * 26.0f},
            {std::max(20.0f, bar.size.x - 64.0f), 22.0f}};
}

void CodeEditor::open_search(bool replace)
{
    if (!search_open_ && buffer().has_selection()) {
        const std::string selected = buffer().selection_text();
        if (!selected.empty() && selected.find('\n') == std::string::npos) search_query_ = selected;
    }
    search_open_ = true;
    replace_mode_ = replace;
    search_field_ = 0;
    preedit_.clear();
    mark_layout_dirty();
    update_ime_cursor_area();
    set_status(replace ? "Replace" : "Search", false);
}

void CodeEditor::close_search()
{
    if (!search_open_) return;
    search_open_ = false;
    preedit_.clear();
    mark_layout_dirty();
    update_ime_cursor_area();
    set_status({}, false);
}

bool CodeEditor::find_next_match(bool backwards)
{
    if (search_query_.empty()) {
        set_status("Search text is empty", true);
        return false;
    }
    const bool found = buffer().find_next(search_query_, backwards);
    if (found) ensure_cursor_visible();
    set_status(found ? "Match" : "No matches", !found);
    return found;
}

void CodeEditor::replace_one()
{
    if (!replace_mode_ || search_query_.empty()) return;
    if (!buffer().has_selection() || buffer().selection_text() != search_query_) {
        if (!find_next_match(false)) return;
    }
    if (buffer().selection_text() != search_query_) return;
    buffer().replace_selection(replace_text_);
    find_next_match(false);
    ensure_cursor_visible();
    set_status("Replaced", false);
}

void CodeEditor::replace_all()
{
    if (!replace_mode_ || search_query_.empty()) {
        set_status("Search text is empty", true);
        return;
    }
    buffer().set_cursor({0, 0}, false);
    int count = 0;
    while (buffer().find_next(search_query_, false)) {
        if (!buffer().replace_selection(replace_text_)) break;
        ++count;
        if (count > 100000) break;
    }
    ensure_cursor_visible();
    set_status(count > 0 ? "Replaced " + std::to_string(count) : "No matches", count == 0);
    update_ime_cursor_area();
}

void CodeEditor::insert_search_text(std::string_view text)
{
    preedit_.clear();
    std::string& target = search_field_ == 0 ? search_query_ : replace_text_;
    target += std::string(text);
    mark_layout_dirty();
    update_ime_cursor_area();
}

bool CodeEditor::handle_search_key(xel::event::KeyCode key, xel::event::Modifier mods)
{
    const bool shift = xel::event::has_modifier(mods, xel::event::Modifier::Shift);
    const bool ctrl = xel::event::has_modifier(mods, xel::event::Modifier::Control);
    if (key == xel::event::KeyCode::Escape) {
        close_search();
        return true;
    }
    if (key == xel::event::KeyCode::Backspace) {
        std::string& target = search_field_ == 0 ? search_query_ : replace_text_;
        if (!target.empty()) {
            const std::size_t prev = xel::graphics::utf8_prev(target, target.size());
            target.erase(prev);
            mark_layout_dirty();
            update_ime_cursor_area();
        }
        return true;
    }
    if (key == xel::event::KeyCode::Enter || key == xel::event::KeyCode::KeypadEnter) {
        if (replace_mode_ && ctrl) replace_all();
        else if (replace_mode_ && search_field_ == 1) replace_one();
        else find_next_match(shift);
        return true;
    }
    if (key == xel::event::KeyCode::Tab) {
        if (replace_mode_) {
            search_field_ = (search_field_ + 1) % 2;
            preedit_.clear();
            update_ime_cursor_area();
        } else {
            find_next_match(shift);
        }
        return true;
    }
    return true;
}

void CodeEditor::arrange(xel::ui::Rect slot)
{
    set_geometry(slot);
    clamp_scroll();
    ensure_cursor_visible();
}

float CodeEditor::text_width(std::string_view text, float size) const
{
    if (text.empty()) return 0.0f;
    if (auto* atlas = font_atlas()) {
        return atlas->measure(text, size).x;
    }
    return static_cast<float>(text.size()) * size * 0.5f;
}

float CodeEditor::line_height_for(float size) const
{
    if (auto* atlas = font_atlas()) {
        return std::max(atlas->line_height(size), size);
    }
    return size * 1.25f;
}

CodeEditor::Layout CodeEditor::compute_layout() const
{
    const RectMetrics m = rect_metrics();
    Layout layout;
    layout.toolbar = {{bounds_.pos.x, bounds_.pos.y}, {bounds_.size.x, m.toolbar_height}};
    layout.tabs = {{bounds_.pos.x, layout.toolbar.bottom()}, {bounds_.size.x, m.tab_height}};
    const float status_y = bounds_.pos.y + std::max(0.0f, bounds_.size.y - m.status_height);
    layout.status = {{bounds_.pos.x, status_y}, {bounds_.size.x, m.status_height}};
    const float body_y = layout.tabs.bottom();
    const float body_h = std::max(0.0f, status_y - body_y);
    layout.body = {{bounds_.pos.x, body_y}, {bounds_.size.x, body_h}};

    std::size_t digits = 1;
    std::size_t count = std::max<std::size_t>(1, buffer().line_count());
    while (count >= 10) {
        ++digits;
        count /= 10;
    }
    digits = std::max<std::size_t>(digits, 2);
    const float number_width = text_width(std::string(digits, '0'), m.gutter_font_size);
    float gutter_width = std::max(46.0f, number_width + 22.0f);
    gutter_width = std::min(gutter_width, std::max(0.0f, layout.body.size.x * 0.35f));
    layout.gutter = {{layout.body.pos.x, layout.body.pos.y},
                     {gutter_width, layout.body.size.y}};
    layout.code = {{layout.body.pos.x + gutter_width, layout.body.pos.y},
                   {std::max(0.0f, layout.body.size.x - gutter_width), layout.body.size.y}};
    layout.line_height = std::max(22.0f, line_height_for(m.code_font_size) + 4.0f);
    return layout;
}

CodeEditor::ScrollMetrics CodeEditor::compute_scroll(const Layout& layout) const
{
    const RectMetrics m = rect_metrics();
    ScrollMetrics out;
    const float view_w = std::max(1.0f, layout.code.size.x - m.code_pad_x * 2.0f);
    const float view_h = std::max(1.0f, layout.code.size.y - m.code_pad_y * 2.0f);
    const Tab& tab = active_tab();
    const auto* atlas = font_atlas();
    if (tab.width_revision != tab.buffer.revision() || tab.width_atlas != atlas ||
        tab.width_font_size != m.code_font_size) {
        float widest = 0.0f;
        for (const std::string& line : tab.buffer.lines()) {
            widest = std::max(widest, text_width(line, m.code_font_size));
        }
        tab.content_width = widest;
        tab.width_revision = tab.buffer.revision();
        tab.width_atlas = atlas;
        tab.width_font_size = m.code_font_size;
    }
    const float content_w = tab.content_width;
    const float content_h = static_cast<float>(buffer().line_count()) * layout.line_height;
    out.max_x = std::max(0.0f, content_w - view_w);
    out.max_y = std::max(0.0f, content_h - view_h);
    const float sx = std::clamp(scroll_x_, 0.0f, out.max_x);
    const float sy = std::clamp(scroll_y_, 0.0f, out.max_y);

    if (out.max_y > 0.5f) {
        out.vertical = true;
        const float track_x = layout.code.right() - m.scroll_size;
        out.v_track = {{track_x, layout.code.top()}, {m.scroll_size, layout.code.size.y}};
        const float track_h = layout.code.size.y;
        const float thumb_h = std::clamp(view_h / std::max(1.0f, content_h) * track_h,
                                         m.min_thumb, std::max(m.min_thumb, track_h));
        const float travel = std::max(0.0f, track_h - thumb_h);
        const float thumb_y = layout.code.top() + (out.max_y > 0.0f ? sy / out.max_y * travel : 0.0f);
        out.v_thumb = {{track_x + (m.scroll_size - m.thumb_size) * 0.5f, thumb_y},
                       {m.thumb_size, thumb_h}};
    }

    if (out.max_x > 0.5f) {
        out.horizontal = true;
        const float track_y = layout.code.bottom() - m.scroll_size;
        out.h_track = {{layout.code.left(), track_y}, {layout.code.size.x, m.scroll_size}};
        const float track_w = layout.code.size.x;
        const float thumb_w = std::clamp(view_w / std::max(1.0f, content_w) * track_w,
                                         m.min_thumb, std::max(m.min_thumb, track_w));
        const float travel = std::max(0.0f, track_w - thumb_w);
        const float thumb_x = layout.code.left() + (out.max_x > 0.0f ? sx / out.max_x * travel : 0.0f);
        out.h_thumb = {{thumb_x, track_y + (m.scroll_size - m.thumb_size) * 0.5f},
                       {thumb_w, m.thumb_size}};
    }
    return out;
}

void CodeEditor::clamp_scroll()
{
    const Layout layout = compute_layout();
    const ScrollMetrics scroll = compute_scroll(layout);
    scroll_x_ = std::clamp(scroll_x_, 0.0f, scroll.max_x);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, scroll.max_y);
}

void CodeEditor::sync_ime_active()
{
    if (auto* ctx = context()) {
        if (ctx->ime.set_active) ctx->ime.set_active(is_focused() && is_enabled());
    }
}

void CodeEditor::update_ime_cursor_area()
{
    auto* ctx = context();
    if (ctx == nullptr || !ctx->ime.set_cursor_area || !is_focused() || !is_enabled()) return;
    const Layout layout = compute_layout();
    if (search_open_) {
        const xel::ui::Rect field = search_field_rect(search_field_, layout);
        const RectMetrics m = rect_metrics();
        const std::string& value = search_field_ == 0 ? search_query_ : replace_text_;
        const float width = text_width(value, m.code_font_size);
        ctx->ime.set_cursor_area({field.left() + 6.0f + width, field.top() + 3.0f},
                                 {1.0f, std::max(2.0f, field.size.y - 6.0f)});
        return;
    }
    const RectMetrics m = rect_metrics();
    const Cursor cursor = buffer().cursor();
    const std::string& line = buffer().line(cursor.line);
    const float x = layout.code.left() + m.code_pad_x - scroll_x_ +
                    text_width(std::string_view(line).substr(0, cursor.col), m.code_font_size) +
                    text_width(preedit_, m.code_font_size);
    const float y = layout.code.top() + m.code_pad_y +
                    static_cast<float>(cursor.line) * layout.line_height - scroll_y_;
    ctx->ime.set_cursor_area({x, y + 2.0f}, {1.0f, std::max(2.0f, layout.line_height - 4.0f)});
}

void CodeEditor::ensure_cursor_visible()
{
    const Layout layout = compute_layout();
    const ScrollMetrics scroll = compute_scroll(layout);
    const RectMetrics m = rect_metrics();
    const Cursor cursor = buffer().cursor();
    const float row_top = static_cast<float>(cursor.line) * layout.line_height;
    const float view_h = std::max(1.0f, layout.code.size.y - m.code_pad_y * 2.0f);
    if (row_top < scroll_y_) {
        scroll_y_ = row_top;
    } else if (row_top + layout.line_height > scroll_y_ + view_h) {
        scroll_y_ = row_top + layout.line_height - view_h;
    }
    const std::string& line = buffer().line(cursor.line);
    const float cursor_x = text_width(std::string_view(line).substr(0, cursor.col), m.code_font_size);
    const float view_w = std::max(1.0f, layout.code.size.x - m.code_pad_x * 2.0f);
    if (cursor_x < scroll_x_) {
        scroll_x_ = cursor_x;
    } else if (cursor_x > scroll_x_ + view_w - 2.0f) {
        scroll_x_ = cursor_x - view_w + 2.0f;
    }
    scroll_x_ = std::clamp(scroll_x_, 0.0f, scroll.max_x);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, scroll.max_y);
    update_ime_cursor_area();
}

Cursor CodeEditor::cursor_from_point(glm::vec2 pos, const Layout& layout) const
{
    const RectMetrics m = rect_metrics();
    const float local_y = pos.y - (layout.code.top() + m.code_pad_y) + scroll_y_;
    int row = 0;
    if (local_y >= 0.0f) {
        row = static_cast<int>(local_y / layout.line_height);
    }
    row = std::clamp(row, 0, static_cast<int>(buffer().line_count()) - 1);
    const std::string& content = buffer().line(static_cast<std::size_t>(row));
    const float target_x = pos.x - (layout.code.left() + m.code_pad_x) + scroll_x_;
    std::size_t best = 0;
    std::size_t index = 0;
    float pen = 0.0f;
    while (index < content.size()) {
        const std::size_t next = xel::graphics::utf8_next(content, index);
        const float glyph_w = text_width(std::string_view(content).substr(index, next - index),
                                         m.code_font_size);
        const float mid = pen + glyph_w * 0.5f;
        if (target_x >= mid) best = next;
        pen += glyph_w;
        index = next;
    }
    return {static_cast<std::size_t>(row), best};
}

xel::ui::Rect CodeEditor::button_rect(int index, const Layout& layout) const
{
    const RectMetrics m = rect_metrics();
    const float x = layout.toolbar.left() + m.toolbar_gap +
                    static_cast<float>(index) * (m.button_width + m.button_gap);
    const float y = layout.toolbar.top() + (layout.toolbar.size.y - m.button_height) * 0.5f;
    return {{x, y}, {m.button_width, m.button_height}};
}

int CodeEditor::button_at(glm::vec2 pos) const
{
    // hover 热路径只依赖 toolbar 矩形 避免每次鼠标移动都 measure 行号宽度
    const RectMetrics m = rect_metrics();
    const float y = bounds_.pos.y + (m.toolbar_height - m.button_height) * 0.5f;
    for (int i = 0; i < static_cast<int>(kButtonLabels.size()); ++i) {
        const xel::ui::Rect rect{{bounds_.pos.x + m.toolbar_gap +
                                     static_cast<float>(i) * (m.button_width + m.button_gap),
                                 y},
                                {m.button_width, m.button_height}};
        if (rect.contains(pos)) return i;
    }
    return -1;
}

void CodeEditor::activate_button(int index)
{
    switch (index) {
        case 0: new_file(); break;
        case 1: open_dialog(); break;
        case 2: save_current(); break;
        default: break;
    }
    pressed_button_ = -1;
}

void CodeEditor::apply_vertical_drag(float pointer_y, const Layout& layout)
{
    const ScrollMetrics scroll = compute_scroll(layout);
    if (!scroll.vertical) return;
    const float travel = scroll.v_track.size.y - scroll.v_thumb.size.y;
    if (travel <= 0.0f) {
        scroll_y_ = 0.0f;
        return;
    }
    const float position = pointer_y - drag_offset_ - scroll.v_track.top();
    const float t = std::clamp(position / travel, 0.0f, 1.0f);
    scroll_y_ = t * scroll.max_y;
}

void CodeEditor::apply_horizontal_drag(float pointer_x, const Layout& layout)
{
    const ScrollMetrics scroll = compute_scroll(layout);
    if (!scroll.horizontal) return;
    const float travel = scroll.h_track.size.x - scroll.h_thumb.size.x;
    if (travel <= 0.0f) {
        scroll_x_ = 0.0f;
        return;
    }
    const float position = pointer_x - drag_offset_ - scroll.h_track.left();
    const float t = std::clamp(position / travel, 0.0f, 1.0f);
    scroll_x_ = t * scroll.max_x;
}

void CodeEditor::copy_selection()
{
    if (!buffer().has_selection()) {
        set_status("Nothing selected", false);
        return;
    }
    const std::string text = buffer().selection_text();
    if (!clipboard_set_text(text)) {
        set_status("Clipboard unavailable", true);
        return;
    }
    set_status("Copied", false);
}

void CodeEditor::cut_selection()
{
    if (!buffer().has_selection()) {
        set_status("Nothing selected", false);
        return;
    }
    const std::string text = buffer().selection_text();
    if (!clipboard_set_text(text)) {
        set_status("Clipboard unavailable", true);
        return;
    }
    buffer().delete_selection();
    ensure_cursor_visible();
    set_status("Cut", false);
}

void CodeEditor::paste_clipboard()
{
    std::string text;
    if (!clipboard_get_text(text)) {
        set_status("Clipboard empty", false);
        return;
    }
    buffer().insert_text(text);
    ensure_cursor_visible();
    set_status("Pasted", false);
}

bool CodeEditor::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;
    const Layout layout = compute_layout();

    if (layout.tabs.contains(pos)) {
        if (tab_new_rect(layout).contains(pos)) {
            new_tab();
            set_status("New tab", false);
            return true;
        }
        bool on_close = false;
        const int tab = tab_at(pos, on_close);
        if (tab >= 0) {
            if (on_close) close_tab(static_cast<std::size_t>(tab));
            else switch_tab(static_cast<std::size_t>(tab));
            return true;
        }
        return true;
    }

    if (search_open_) {
        const xel::ui::Rect bar = search_bar_rect(layout);
        if (bar.contains(pos)) {
            for (int field = 0; field < (replace_mode_ ? 2 : 1); ++field) {
                if (search_field_rect(field, layout).contains(pos)) {
                    search_field_ = field;
                    preedit_.clear();
                    update_ime_cursor_area();
                    break;
                }
            }
            return true;
        }
    }

    const int button_index = button_at(pos);
    if (button_index >= 0) {
        pressed_button_ = button_index;
        hover_button_ = button_index;
        return true;
    }

    const ScrollMetrics scroll = compute_scroll(layout);
    if (scroll.vertical && scroll.v_track.contains(pos)) {
        drag_ = DragMode::ScrollV;
        drag_offset_ = scroll.v_thumb.contains(pos)
            ? pos.y - scroll.v_thumb.top()
            : scroll.v_thumb.size.y * 0.5f;
        apply_vertical_drag(pos.y, layout);
        return true;
    }
    if (scroll.horizontal && scroll.h_track.contains(pos)) {
        drag_ = DragMode::ScrollH;
        drag_offset_ = scroll.h_thumb.contains(pos)
            ? pos.x - scroll.h_thumb.left()
            : scroll.h_thumb.size.x * 0.5f;
        apply_horizontal_drag(pos.x, layout);
        return true;
    }

    if (layout.body.contains(pos)) {
        bool extend = false;
        if (const auto* ctx = context()) {
            extend = xel::event::has_modifier(ctx->modifiers, xel::event::Modifier::Shift);
        }
        buffer().set_cursor(cursor_from_point(pos, layout), extend);
        drag_ = DragMode::SelectText;
        ensure_cursor_visible();
        update_ime_cursor_area();
        set_status({}, false);
        return true;
    }
    return false;
}

bool CodeEditor::on_mouse_move(glm::vec2 pos)
{
    if (drag_ == DragMode::SelectText) {
        const Layout layout = compute_layout();
        buffer().set_cursor(cursor_from_point(pos, layout), true);
        ensure_cursor_visible();
        return true;
    }
    if (drag_ == DragMode::ScrollV) {
        apply_vertical_drag(pos.y, compute_layout());
        return true;
    }
    if (drag_ == DragMode::ScrollH) {
        apply_horizontal_drag(pos.x, compute_layout());
        return true;
    }
    hover_button_ = button_at(pos);
    return false;
}

bool CodeEditor::on_mouse_up(glm::vec2, int button)
{
    if (button != 0) return false;
    drag_ = DragMode::None;
    pressed_button_ = -1;
    return true;
}

bool CodeEditor::on_click(glm::vec2 pos, int button)
{
    if (button != 0) return false;
    const int index = button_at(pos);
    if (index >= 0) {
        activate_button(index);
        return true;
    }
    return false;
}

void CodeEditor::on_mouse_leave()
{
    if (drag_ == DragMode::None) hover_button_ = -1;
}

bool CodeEditor::on_scroll(glm::vec2, glm::vec2 delta)
{
    const Layout layout = compute_layout();
    scroll_y_ -= delta.y * layout.line_height * 3.0f;
    scroll_x_ -= delta.x * 36.0f;
    clamp_scroll();
    update_ime_cursor_area();
    return true;
}

bool CodeEditor::on_key_down(xel::event::KeyCode key, xel::event::Modifier mods)
{
    const bool shift = xel::event::has_modifier(mods, xel::event::Modifier::Shift);
    const bool ctrl = xel::event::has_modifier(mods, xel::event::Modifier::Control);

    if (search_open_) {
        if (ctrl && key == xel::event::KeyCode::F) {
            replace_mode_ = false;
            search_field_ = 0;
            return true;
        }
        if (ctrl && key == xel::event::KeyCode::H) {
            replace_mode_ = true;
            search_field_ = 0;
            return true;
        }
        return handle_search_key(key, mods);
    }

    if (!preedit_.empty()) {
        if (key == xel::event::KeyCode::Escape) {
            preedit_.clear();
            mark_layout_dirty();
            update_ime_cursor_area();
            return true;
        }
        if (key == xel::event::KeyCode::Backspace) {
            const std::size_t prev = xel::graphics::utf8_prev(preedit_, preedit_.size());
            preedit_.erase(prev);
            mark_layout_dirty();
            update_ime_cursor_area();
            return true;
        }
    }

    if (ctrl) {
        switch (key) {
            case xel::event::KeyCode::F:
                open_search(false);
                return true;
            case xel::event::KeyCode::H:
                open_search(true);
                return true;
            case xel::event::KeyCode::W:
                close_tab(active_index_);
                return true;
            case xel::event::KeyCode::A:
                buffer().select_all();
                ensure_cursor_visible();
                return true;
            case xel::event::KeyCode::C:
                copy_selection();
                return true;
            case xel::event::KeyCode::X:
                cut_selection();
                return true;
            case xel::event::KeyCode::V:
                paste_clipboard();
                return true;
            case xel::event::KeyCode::Z:
                if (shift) buffer().redo();
                else buffer().undo();
                ensure_cursor_visible();
                set_status({}, false);
                return true;
            case xel::event::KeyCode::Y:
                buffer().redo();
                ensure_cursor_visible();
                set_status({}, false);
                return true;
            case xel::event::KeyCode::S:
                save_current();
                return true;
            case xel::event::KeyCode::O:
                open_dialog();
                return true;
            case xel::event::KeyCode::N:
                new_file();
                return true;
            case xel::event::KeyCode::Home:
                buffer().move_home(shift, true);
                ensure_cursor_visible();
                return true;
            case xel::event::KeyCode::End:
                buffer().move_end(shift, true);
                ensure_cursor_visible();
                return true;
            case xel::event::KeyCode::Left:
                buffer().move_left(shift, true);
                ensure_cursor_visible();
                return true;
            case xel::event::KeyCode::Right:
                buffer().move_right(shift, true);
                ensure_cursor_visible();
                return true;
            case xel::event::KeyCode::Tab: {
                if (tabs_.size() > 1) {
                    const std::size_t next = shift
                        ? (active_index_ + tabs_.size() - 1) % tabs_.size()
                        : (active_index_ + 1) % tabs_.size();
                    switch_tab(next);
                }
                return true;
            }
            default:
                break;
        }
    }

    switch (key) {
        case xel::event::KeyCode::Backspace:
            buffer().backspace();
            ensure_cursor_visible();
            set_status({}, false);
            return true;
        case xel::event::KeyCode::Delete:
            buffer().delete_forward();
            ensure_cursor_visible();
            set_status({}, false);
            return true;
        case xel::event::KeyCode::Enter:
        case xel::event::KeyCode::KeypadEnter:
            buffer().insert_newline_auto_indent();
            ensure_cursor_visible();
            set_status({}, false);
            return true;
        case xel::event::KeyCode::Tab:
            buffer().insert_indent(4);
            ensure_cursor_visible();
            set_status({}, false);
            return true;
        case xel::event::KeyCode::Left:
            buffer().move_left(shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::Right:
            buffer().move_right(shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::Up:
            buffer().move_vertical(-1, shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::Down:
            buffer().move_vertical(1, shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::PageUp:
            buffer().move_vertical(-12, shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::PageDown:
            buffer().move_vertical(12, shift);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::Home:
            buffer().move_home(shift, false);
            ensure_cursor_visible();
            return true;
        case xel::event::KeyCode::End:
            buffer().move_end(shift, false);
            ensure_cursor_visible();
            return true;
        default:
            return false;
    }
}

bool CodeEditor::on_char(char32_t codepoint)
{
    if (codepoint < 32 || codepoint == 0x7F) return false;
    if (search_open_) {
        insert_search_text(xel::graphics::utf8_encode(codepoint));
        return true;
    }
    preedit_.clear();
    buffer().insert_text(xel::graphics::utf8_encode(codepoint));
    ensure_cursor_visible();
    set_status({}, false);
    return true;
}

bool CodeEditor::on_event(xel::ui::input::Event& event)
{
    if (event.kind == xel::ui::input::Event::Kind::ImePreedit) {
        if (!is_enabled()) return false;
        preedit_ = event.text;
        mark_layout_dirty();
        update_ime_cursor_area();
        event.consume();
        return true;
    }
    if (event.kind == xel::ui::input::Event::Kind::ImeCommit) {
        if (!is_enabled()) return false;
        const std::string text = event.text;
        preedit_.clear();
        if (search_open_) {
            if (!text.empty()) insert_search_text(text);
            else mark_layout_dirty();
        } else if (!text.empty()) {
            buffer().insert_text(text);
            ensure_cursor_visible();
            set_status({}, false);
        }
        mark_layout_dirty();
        update_ime_cursor_area();
        event.consume();
        return true;
    }
    return xel::ui::Node::on_event(event);
}

void CodeEditor::on_focus_gained()
{
    xel::ui::Node::on_focus_gained();
    sync_ime_active();
    update_ime_cursor_area();
    mark_layout_dirty();
}

void CodeEditor::on_focus_lost()
{
    drag_ = DragMode::None;
    pressed_button_ = -1;
    preedit_.clear();
    mark_layout_dirty();
    xel::ui::Node::on_focus_lost();
    sync_ime_active();
}

void CodeEditor::paint(xel::ui::PaintContext& ctx) const
{
    const RectPalette palette = rect_palette();
    const RectMetrics metrics = rect_metrics();
    const Layout layout = compute_layout();
    const ScrollMetrics scroll = compute_scroll(layout);
    xel::graphics::DrawList& list = ctx.list;
    xel::graphics::FontAtlas* atlas = font_atlas();

    // 底层背景：全部直角矩形 无圆角/阴影/渐变
    fill_rect(list, {{bounds_.pos.x, bounds_.pos.y}, bounds_.size}, palette.window_bg);
    fill_rect(list, layout.toolbar, palette.toolbar_bg);
    fill_rect(list, layout.tabs, palette.gutter_bg);
    fill_rect(list, layout.gutter, palette.gutter_bg);
    fill_rect(list, layout.code, palette.editor_bg);
    fill_rect(list, layout.status, palette.status_bg);

    // 1px crisp 分隔线
    const float toolbar_bottom = layout.toolbar.bottom() - 1.0f;
    fill_rect(list, {{layout.toolbar.left(), toolbar_bottom}, {layout.toolbar.size.x, 1.0f}},
              palette.border);
    fill_rect(list, {{layout.tabs.left(), layout.tabs.bottom() - 1.0f},
                     {layout.tabs.size.x, 1.0f}},
              palette.border);
    const float status_top = layout.status.top();
    fill_rect(list, {{layout.status.left(), status_top}, {layout.status.size.x, 1.0f}},
              palette.border);
    const float gutter_right = layout.gutter.right() - 1.0f;
    fill_rect(list, {{gutter_right, layout.body.top()}, {1.0f, layout.body.size.y}},
              palette.border);

    auto draw_text = [&](float x, float y, float size, std::string_view text, glm::vec4 color,
                         const xel::ui::Rect& clip) {
        if (atlas == nullptr || text.empty()) return;
        atlas->append_text(list, x, y, size, text, color, clip_of(clip));
    };

    // ── 工具栏 ────────────────────────────────────────────────
    list.push_clip(rect_vec(layout.toolbar));
    for (int i = 0; i < static_cast<int>(kButtonLabels.size()); ++i) {
        const xel::ui::Rect rect = button_rect(i, layout);
        glm::vec4 fill = palette.button_bg;
        if (i == pressed_button_) fill = palette.button_pressed;
        else if (i == hover_button_) fill = palette.button_hover;
        fill_rect(list, rect, fill);
        frame_rect(list, rect, i == hover_button_ ? palette.accent : palette.border);
        if (atlas != nullptr) {
            const std::string_view label = kButtonLabels[static_cast<std::size_t>(i)];
            const glm::vec2 measured = atlas->measure(label, metrics.toolbar_font_size);
            const float text_x = rect.left() + (rect.size.x - measured.x) * 0.5f;
            const float text_y = rect.top() + (rect.size.y - measured.y) * 0.5f;
            draw_text(text_x, text_y, metrics.toolbar_font_size, label, palette.text, rect);
        }
    }
    if (atlas != nullptr) {
        const RectMetrics m = metrics;
        const float buttons_right = button_rect(static_cast<int>(kButtonLabels.size()) - 1, layout).right();
        const float indicator_x = buttons_right + m.toolbar_gap + 6.0f;
        const float indicator_y = layout.toolbar.top() + (layout.toolbar.size.y - 8.0f) * 0.5f;
        const xel::ui::Rect indicator{{indicator_x, indicator_y}, {8.0f, 8.0f}};
        if (buffer().dirty()) {
            fill_rect(list, indicator, palette.accent);
        } else {
            frame_rect(list, indicator, palette.muted);
        }
        const float name_x = indicator.right() + 8.0f;
        const float line_h = line_height_for(m.toolbar_font_size);
        const float name_y = layout.toolbar.top() + (layout.toolbar.size.y - line_h) * 0.5f;
        draw_text(name_x, name_y, m.toolbar_font_size, active_tab().name, palette.text, layout.toolbar);

        const std::string_view tag = "XEL";
        const float tag_w = atlas->measure(tag, m.toolbar_font_size).x;
        const float tag_x = layout.toolbar.right() - m.toolbar_gap - tag_w;
        draw_text(tag_x, name_y, m.toolbar_font_size, tag, palette.muted, layout.toolbar);
    }
    list.pop_clip();

    // 页签栏
    list.push_clip(rect_vec(layout.tabs));
    if (atlas != nullptr) {
        const float tab_font = metrics.toolbar_font_size;
        const float line_h = line_height_for(tab_font);
        for (std::size_t i = 0; i < tabs_.size(); ++i) {
            const xel::ui::Rect rect = tab_rect(i, layout);
            const bool active = i == active_index_;
            fill_rect(list, rect, active ? palette.editor_bg : palette.toolbar_bg);
            frame_rect(list, rect, active ? palette.accent : palette.border);
            const float text_y = rect.top() + (rect.size.y - line_h) * 0.5f;
            const std::string& name = tabs_[i]->name;
            draw_text(rect.left() + 8.0f, text_y, tab_font, name,
                      active ? palette.text : palette.muted,
                      {{rect.left() + 2.0f, rect.top()}, {rect.size.x - 26.0f, rect.size.y}});
            if (tabs_[i]->buffer.dirty()) {
                fill_rect(list, {{rect.left() + 4.0f, rect.top() + 10.0f}, {4.0f, 4.0f}},
                          palette.accent);
            }
            draw_text(rect.right() - 18.0f, text_y, tab_font, "x", palette.muted, rect);
        }
        const xel::ui::Rect plus = tab_new_rect(layout);
        fill_rect(list, plus, palette.button_bg);
        frame_rect(list, plus, palette.border);
        draw_text(plus.left() + 9.0f, plus.top() + (plus.size.y - line_h) * 0.5f, tab_font,
                  "+", palette.text, plus);
    }
    list.pop_clip();

    // ── 行号栏 ────────────────────────────────────────────────
    const float body_top = layout.body.top();
    const float body_bottom = layout.body.bottom();
    const float content_top = layout.code.top() + metrics.code_pad_y;
    const float first_row_f = layout.line_height > 0.0f
        ? std::max(0.0f, std::floor(scroll_y_ / layout.line_height))
        : 0.0f;
    const std::size_t first_row = static_cast<std::size_t>(first_row_f);
    const std::size_t last_row = std::min(
        buffer().line_count(),
        first_row + static_cast<std::size_t>(std::ceil(layout.code.size.y / layout.line_height)) + 2);

    if (layout.gutter.size.x > 0.0f && layout.gutter.size.y > 0.0f) {
        list.push_clip(rect_vec(layout.gutter));
        const std::size_t cursor_row = buffer().cursor().line;
        const float glyph_h = line_height_for(metrics.gutter_font_size);
        for (std::size_t row = first_row; row < last_row; ++row) {
            const float row_top = content_top + static_cast<float>(row) * layout.line_height - scroll_y_;
            if (row_top + layout.line_height < body_top || row_top > body_bottom) continue;
            if (row == cursor_row) {
                fill_rect(list, {{layout.gutter.left(), row_top},
                                 {layout.gutter.size.x, layout.line_height}},
                          palette.gutter_active);
            }
            if (atlas != nullptr) {
                const std::string number = std::to_string(row + 1);
                const float number_w = atlas->measure(number, metrics.gutter_font_size).x;
                const float number_x = layout.gutter.right() - 10.0f - number_w;
                const float number_y = row_top + (layout.line_height - glyph_h) * 0.5f;
                draw_text(number_x, number_y, metrics.gutter_font_size, number,
                          row == cursor_row ? palette.text : palette.muted, layout.gutter);
            }
        }
        list.pop_clip();
    }

    // ── 代码区 ────────────────────────────────────────────────
    if (layout.code.size.x > 0.0f && layout.code.size.y > 0.0f) {
        const Tab& tab = active_tab();
        if (tab.highlight_revision != tab.buffer.revision()) {
            tab.highlight_revision = tab.buffer.revision();
            tab.highlight_spans.clear();
            tab.highlight_ready.clear();
        }
        list.push_clip(rect_vec(layout.code));
        const Cursor cursor = buffer().cursor();
        const bool has_selection = buffer().has_selection();
        const Cursor sel_start = has_selection ? buffer().selection_start() : Cursor{};
        const Cursor sel_end = has_selection ? buffer().selection_end() : Cursor{};
        const float font_line_h = line_height_for(metrics.code_font_size);

        for (std::size_t row = first_row; row < last_row; ++row) {
            const float row_top = content_top + static_cast<float>(row) * layout.line_height - scroll_y_;
            if (row_top + layout.line_height < layout.code.top() || row_top > layout.code.bottom()) {
                continue;
            }
            const std::string& content = buffer().line(row);

            if (row == cursor.line) {
                fill_rect(list, {{layout.code.left(), row_top},
                                 {layout.code.size.x, layout.line_height}},
                          palette.line_active);
            }

            // 选区按行裁剪 整行选中时覆盖换行位置
            if (has_selection && row >= sel_start.line && row <= sel_end.line) {
                std::size_t start_col = 0;
                std::size_t end_col = 0;
                bool includes_newline = false;
                bool row_selected = false;
                if (sel_start.line == sel_end.line) {
                    if (row == sel_start.line && sel_start.col < sel_end.col) {
                        start_col = sel_start.col;
                        end_col = sel_end.col;
                        row_selected = true;
                    }
                } else if (row == sel_start.line) {
                    start_col = sel_start.col;
                    end_col = content.size();
                    includes_newline = true;
                    row_selected = true;
                } else if (row == sel_end.line) {
                    start_col = 0;
                    end_col = sel_end.col;
                    row_selected = end_col > 0;
                } else if (row > sel_start.line && row < sel_end.line) {
                    start_col = 0;
                    end_col = content.size();
                    includes_newline = true;
                    row_selected = true;
                }
                if (row_selected) {
                    const float x0 = text_width(std::string_view(content).substr(0, start_col),
                                                metrics.code_font_size);
                    const float x1 = text_width(std::string_view(content).substr(0, end_col),
                                                metrics.code_font_size);
                    float bg_w = x1 - x0;
                    if (includes_newline) bg_w += metrics.selection_eol_width;
                    bg_w = std::max(1.0f, bg_w);
                    fill_rect(list, {{layout.code.left() + metrics.code_pad_x - scroll_x_ + x0,
                                      row_top}, {bg_w, layout.line_height}}, palette.selection);
                }
            }

            const float text_x = layout.code.left() + metrics.code_pad_x - scroll_x_;
            const float text_y = row_top + (layout.line_height - font_line_h) * 0.5f;
            if (atlas != nullptr && !content.empty()) {
                if (row >= tab.highlight_spans.size()) {
                    tab.highlight_spans.resize(row + 1);
                    tab.highlight_ready.resize(row + 1, 0);
                }
                if (tab.highlight_ready[row] == 0) {
                    tab.highlight_spans[row] = highlight_xel_line(content);
                    tab.highlight_ready[row] = 1;
                }
                const std::vector<TokenSpan>& spans = tab.highlight_spans[row];
                std::size_t pos = 0;
                float pen_x = text_x;
                for (const TokenSpan& span : spans) {
                    if (span.start > pos) {
                        const std::string_view gap = std::string_view(content).substr(pos, span.start - pos);
                        draw_text(pen_x, text_y, metrics.code_font_size, gap, palette.text, layout.code);
                        pen_x += text_width(gap, metrics.code_font_size);
                    }
                    if (span.end > span.start) {
                        const std::string_view piece =
                            std::string_view(content).substr(span.start, span.end - span.start);
                        draw_text(pen_x, text_y, metrics.code_font_size, piece,
                                  color_for(span.kind, palette), layout.code);
                        pen_x += text_width(piece, metrics.code_font_size);
                    }
                    pos = span.end;
                }
                if (pos < content.size()) {
                    const std::string_view tail = std::string_view(content).substr(pos);
                    draw_text(pen_x, text_y, metrics.code_font_size, tail, palette.text, layout.code);
                }
            }

            if (is_focused() && row == cursor.line) {
                const float cursor_x = text_x + text_width(
                    std::string_view(content).substr(0, cursor.col), metrics.code_font_size);
                const float cursor_h = std::max(2.0f, layout.line_height - 4.0f);
                const float preedit_w = search_open_ ? 0.0f : text_width(preedit_, metrics.code_font_size);
                if (!search_open_ && !preedit_.empty()) {
                    fill_rect(list, {{cursor_x, row_top + 2.0f}, {std::max(1.0f, preedit_w), cursor_h}},
                              palette.line_active);
                    draw_text(cursor_x, text_y, metrics.code_font_size, preedit_, palette.accent,
                              layout.code);
                    fill_rect(list, {{cursor_x, row_top + layout.line_height - 3.0f},
                                     {std::max(1.0f, preedit_w), 1.0f}},
                              palette.accent);
                }
                fill_rect(list, {{cursor_x + preedit_w, row_top + 2.0f}, {2.0f, cursor_h}},
                          palette.cursor);
            }
        }
        list.pop_clip();
    }

    // ── 滚动条：贴边 Overlay 直角滑块 ───────────────────────────
    if (scroll.vertical) {
        fill_rect(list, scroll.v_track, palette.scroll_track);
        const bool active = drag_ == DragMode::ScrollV;
        fill_rect(list, scroll.v_thumb, active ? palette.thumb_hover : palette.thumb);
    }
    if (scroll.horizontal) {
        fill_rect(list, scroll.h_track, palette.scroll_track);
        const bool active = drag_ == DragMode::ScrollH;
        fill_rect(list, scroll.h_thumb, active ? palette.thumb_hover : palette.thumb);
    }

    // ── 搜索 / 替换 Overlay ────────────────────────────────────
    if (search_open_ && layout.code.size.x > 0.0f && layout.code.size.y > 0.0f) {
        list.push_clip(rect_vec(layout.code));
        const xel::ui::Rect bar = search_bar_rect(layout);
        fill_rect(list, bar, palette.toolbar_bg);
        frame_rect(list, bar, palette.accent);
        const int fields = replace_mode_ ? 2 : 1;
        for (int field = 0; field < fields; ++field) {
            const xel::ui::Rect rect = search_field_rect(field, layout);
            fill_rect(list, rect, palette.editor_bg);
            frame_rect(list, rect, field == search_field_ ? palette.accent : palette.border);
            const std::string& value = field == 0 ? search_query_ : replace_text_;
            const float line_h = line_height_for(metrics.toolbar_font_size);
            const float text_y = rect.top() + (rect.size.y - line_h) * 0.5f;
            draw_text(rect.left() + 6.0f, text_y, metrics.toolbar_font_size, value, palette.text,
                      rect);
            if (field == search_field_ && !preedit_.empty()) {
                const float prefix = text_width(value, metrics.toolbar_font_size);
                draw_text(rect.left() + 6.0f + prefix, text_y, metrics.toolbar_font_size,
                          preedit_, palette.accent, rect);
                fill_rect(list, {{rect.left() + 6.0f + prefix,
                                  rect.bottom() - 4.0f},
                                 {std::max(1.0f, text_width(preedit_, metrics.toolbar_font_size)),
                                  1.0f}},
                          palette.accent);
            }
        }
        draw_text(bar.left() + 8.0f, bar.top() + 8.0f, metrics.toolbar_font_size, "Find", palette.muted,
                  bar);
        if (replace_mode_) {
            draw_text(bar.left() + 8.0f, bar.top() + 34.0f, metrics.toolbar_font_size, "Replace",
                      palette.muted, bar);
        }
        list.pop_clip();
    }

    // ── 状态栏 ────────────────────────────────────────────────
    if (atlas != nullptr && layout.status.size.x > 0.0f && layout.status.size.y > 0.0f) {
        list.push_clip(rect_vec(layout.status));
        const Cursor cursor = buffer().cursor();
        const std::string& line = buffer().line(cursor.line);
        const std::size_t display_col = column_for_display(line, cursor.col);
        char info[192] = {};
        std::snprintf(info, sizeof(info), "Ln %zu, Col %zu    UTF-8    XEL    Lines %zu%s",
                      cursor.line + 1, display_col, buffer().line_count(),
                      buffer().dirty() ? "    Modified" : "");
        const float status_line_h = line_height_for(metrics.status_font_size);
        const float status_y = layout.status.top() +
                               (layout.status.size.y - status_line_h) * 0.5f;
        draw_text(layout.status.left() + 12.0f, status_y, metrics.status_font_size,
                  info, palette.muted, layout.status);

        if (!status_text_.empty()) {
            const float text_w = atlas->measure(status_text_, metrics.status_font_size).x;
            const float text_x = layout.status.right() - 12.0f - text_w;
            draw_text(text_x, status_y, metrics.status_font_size, status_text_,
                      status_error_ ? palette.error : palette.muted, layout.status);
        }
        list.pop_clip();
    }
}
} // namespace code_editor
