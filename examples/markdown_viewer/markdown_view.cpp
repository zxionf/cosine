#include "markdown_view.hpp"

#include "core/utf8.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/widgets/containers/scroll_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace md
{
namespace
{
struct Token
{
    std::string text;
    std::uint8_t flags = 0;
    bool space = false;
    bool break_line = false;
    bool image = false;
    std::string image_path;
    float width = 0.0f;
};

struct Chunk
{
    std::string text;
    std::uint8_t flags = 0;
    float x = 0.0f;
    float width = 0.0f;
};

bool is_cjk(char32_t cp)
{
    return (cp >= 0x2E80 && cp <= 0x9FFF) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFF00 && cp <= 0xFFEF);
}

bool is_space(char32_t cp)
{
    return cp == U' ' || cp == U'\t';
}

glm::vec4 rect_vec(const xel::ui::Rect& rect)
{
    return {rect.pos.x, rect.pos.y, rect.size.x, rect.size.y};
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
    xel::graphics::draw_frame(list, rect_vec(rect), 0.0f, style);
}
} // namespace

MarkdownDocument::MarkdownDocument(Document document) : document_(std::move(document))
{
    set_fill(true, false);
}

void MarkdownDocument::set_document(Document document)
{
    document_ = std::move(document);
    layout_dirty_ = true;
    ops_.clear();
    mark_layout_dirty();
}

std::size_t MarkdownDocument::image_op_count() const
{
    std::size_t count = 0;
    for (const Op& op : ops_) {
        if (op.kind == Op::Kind::Image) ++count;
    }
    return count;
}

ImageResource MarkdownDocument::image_for(const std::string& path) const
{
    if (path.empty()) return {};
    if (const auto it = image_cache_.find(path); it != image_cache_.end()) return it->second;
    ImageResource result;
    if (image_loader_) result = image_loader_(path);
    image_cache_[path] = result;
    return result;
}

float MarkdownDocument::text_width(std::string_view text, float size) const
{
    if (text.empty()) return 0.0f;
    if (auto* atlas = font_atlas()) {
        return atlas->measure(text, size).x;
    }
    return static_cast<float>(xel::graphics::utf8_codepoint_count(text)) * size * 0.5f;
}

float MarkdownDocument::line_height_for(float size) const
{
    if (auto* atlas = font_atlas()) {
        return std::max(atlas->line_height(size), size);
    }
    return size * 1.25f;
}

std::vector<std::string> MarkdownDocument::wrap_code(std::string_view code, float max_width,
                                                    float font_size) const
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= code.size()) {
        const std::size_t end = code.find('\n', start);
        const std::size_t stop = end == std::string_view::npos ? code.size() : end;
        const std::string_view source = code.substr(start, stop - start);
        if (source.empty()) {
            out.emplace_back();
        } else {
            std::string current;
            std::size_t i = 0;
            while (i < source.size()) {
                const std::size_t before = i;
                (void)xel::graphics::utf8_decode(source, i);
                const std::string_view glyph = source.substr(before, i - before);
                const std::string candidate = current + std::string(glyph);
                if (!current.empty() && text_width(candidate, font_size) > max_width) {
                    out.push_back(std::move(current));
                    current = std::string(glyph);
                } else {
                    current = candidate;
                }
            }
            if (!current.empty()) out.push_back(std::move(current));
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    if (out.empty()) out.emplace_back();
    return out;
}

float MarkdownDocument::layout_inlines(const std::vector<Inline>& inlines, float first_x,
                                       float cont_x, float right_x, float start_y,
                                       float font_size, float line_h, glm::vec4 base_color,
                                       std::uint8_t base_flags)
{
    const MarkdownPalette palette = markdown_palette();
    const float max_token_width = std::max(8.0f, right_x - cont_x);
    std::vector<Token> tokens;
    tokens.reserve(inlines.size() * 2);

    for (const Inline& run : inlines) {
        const std::uint8_t flags = static_cast<std::uint8_t>(run.flags | base_flags);
        if ((run.flags & kInlineBreak) != 0) {
            Token token;
            token.flags = flags;
            token.break_line = true;
            tokens.push_back(std::move(token));
            continue;
        }
        if ((run.flags & kInlineImage) != 0) {
            Token token;
            token.text = run.text;
            token.image_path = run.url;
            token.image = true;
            token.flags = flags;
            tokens.push_back(std::move(token));
            continue;
        }
        std::size_t i = 0;
        while (i < run.text.size()) {
            const std::size_t before = i;
            const char32_t cp = xel::graphics::utf8_decode(run.text, i);
            const std::string_view glyph = std::string_view(run.text).substr(before, i - before);
            if (is_space(cp)) {
                std::string spaces(glyph);
                while (i < run.text.size()) {
                    std::size_t peek = i;
                    const char32_t next = xel::graphics::utf8_decode(run.text, peek);
                    if (!is_space(next)) break;
                    spaces.append(run.text, i, peek - i);
                    i = peek;
                }
                Token token;
                token.text = std::move(spaces);
                token.flags = flags;
                token.space = true;
                tokens.push_back(std::move(token));
                continue;
            }
            if (is_cjk(cp)) {
                const std::string glyph_text(glyph);
                Token token;
                token.text = glyph_text;
                token.flags = flags;
                token.width = text_width(glyph_text, font_size);
                tokens.push_back(std::move(token));
                continue;
            }
            std::string word(glyph);
            while (i < run.text.size()) {
                std::size_t peek = i;
                const char32_t next = xel::graphics::utf8_decode(run.text, peek);
                if (is_space(next) || is_cjk(next)) break;
                word.append(run.text, i, peek - i);
                i = peek;
            }
            const float w = text_width(word, font_size);
            if (w > max_token_width && word.size() > 1) {
                std::size_t pos = 0;
                while (pos < word.size()) {
                    const std::size_t next_pos = xel::graphics::utf8_next(word, pos);
                    const std::string part = word.substr(pos, next_pos - pos);
                    Token token;
                    token.text = part;
                    token.flags = flags;
                    token.width = text_width(part, font_size);
                    tokens.push_back(std::move(token));
                    pos = next_pos;
                }
            } else {
                Token token;
                token.text = std::move(word);
                token.flags = flags;
                token.width = w;
                tokens.push_back(std::move(token));
            }
        }
    }
    for (Token& token : tokens) {
        if (token.width <= 0.0f) token.width = text_width(token.text, font_size);
    }

    const float font_line_h = line_height_for(font_size);
    std::vector<Chunk> line_chunks;
    float line_top = start_y;
    float cur_x = first_x;
    bool line_has = false;

    const auto flush_line = [&]() {
        if (!line_chunks.empty()) {
            const float text_y = line_top + (line_h - font_line_h) * 0.5f;
            for (const Chunk& chunk : line_chunks) {
                if (chunk.flags & kInlineCode) {
                    Op bg;
                    bg.kind = Op::Kind::Fill;
                    bg.x = chunk.x - 2.0f;
                    bg.y = line_top + 2.0f;
                    bg.w = chunk.width + 4.0f;
                    bg.h = std::max(2.0f, line_h - 4.0f);
                    bg.color = palette.inline_code_bg;
                    ops_.push_back(bg);
                }
                glm::vec4 color = base_color;
                if (chunk.flags & kInlineLink) color = palette.link;
                else if (chunk.flags & kInlineCode) color = palette.inline_code_text;
                else if (chunk.flags & kInlineItalic) color = palette.italic;

                Op text;
                text.kind = Op::Kind::Text;
                text.x = chunk.x;
                text.y = text_y;
                text.w = chunk.width;
                text.h = font_line_h;
                text.color = color;
                text.text = chunk.text;
                text.font_size = font_size;
                text.flags = chunk.flags;
                ops_.push_back(std::move(text));

                if (chunk.flags & kInlineLink) {
                    Op rule;
                    rule.kind = Op::Kind::Rule;
                    rule.x = chunk.x;
                    rule.y = text_y + font_line_h - 1.5f;
                    rule.w = chunk.width;
                    rule.h = 1.0f;
                    rule.color = palette.link;
                    ops_.push_back(rule);
                }
                if (chunk.flags & kInlineStrike) {
                    Op rule;
                    rule.kind = Op::Kind::Rule;
                    rule.x = chunk.x;
                    rule.y = line_top + line_h * 0.5f;
                    rule.w = chunk.width;
                    rule.h = 1.0f;
                    rule.color = color;
                    ops_.push_back(rule);
                }
            }
            line_top += line_h;
        }
        line_chunks.clear();
        cur_x = cont_x;
        line_has = false;
    };

    const auto push_chunk = [&](std::string_view text, std::uint8_t flags, float width) {
        if (!line_chunks.empty() && line_chunks.back().flags == flags &&
            std::fabs((line_chunks.back().x + line_chunks.back().width) - cur_x) < 0.05f) {
            line_chunks.back().text.append(text);
            line_chunks.back().width += width;
        } else {
            line_chunks.push_back({std::string(text), flags, cur_x, width});
        }
        cur_x += width;
        line_has = true;
    };

    for (const Token& token : tokens) {
        if (token.break_line) {
            if (line_has) flush_line();
            else line_top += line_h;
            continue;
        }
        if (token.image) {
            if (line_has) flush_line();
            const ImageResource resource = image_for(token.image_path);
            const float avail = std::max(8.0f, right_x - cont_x);
            float w = resource.valid() ? resource.width : 240.0f;
            float h = resource.valid() ? resource.height : 120.0f;
            const float scale = std::min({1.0f, avail / std::max(1.0f, w), 240.0f / std::max(1.0f, h)});
            w *= scale;
            h *= scale;
            Op image;
            image.kind = Op::Kind::Image;
            image.x = cont_x;
            image.y = line_top;
            image.w = w;
            image.h = h;
            image.texture = resource.texture;
            image.text = token.text;
            ops_.push_back(std::move(image));
            line_top += h + 10.0f;
            cur_x = cont_x;
            line_has = false;
            continue;
        }
        if (token.space) {
            if (!line_has) continue;
            if (cur_x + token.width > right_x + 0.01f) {
                flush_line();
                continue;
            }
            push_chunk(token.text, token.flags, token.width);
            continue;
        }
        if (line_has && cur_x + token.width > right_x + 0.01f) {
            flush_line();
        }
        if (cur_x + token.width <= right_x + 0.01f) {
            push_chunk(token.text, token.flags, token.width);
            continue;
        }
        // 单个 token 仍超宽 按码点拆开
        std::size_t pos = 0;
        while (pos < token.text.size()) {
            const std::size_t next = xel::graphics::utf8_next(token.text, pos);
            const std::string_view glyph = std::string_view(token.text).substr(pos, next - pos);
            const float gw = text_width(glyph, font_size);
            if (line_has && cur_x + gw > right_x + 0.01f) flush_line();
            push_chunk(glyph, token.flags, gw);
            pos = next;
        }
    }
    if (line_has) flush_line();
    return line_top;
}

void MarkdownDocument::layout_blocks(const std::vector<Block>& blocks, float left, float width,
                                     float& cursor_y, glm::vec4 base_color)
{
    for (const Block& block : blocks) {
        layout_block(block, left, width, cursor_y, base_color);
    }
}

void MarkdownDocument::layout_table(const Block& block, float left, float width, float& cursor_y,
                                    glm::vec4 base_color)
{
    const MarkdownPalette palette = markdown_palette();
    const MarkdownMetrics metrics = markdown_metrics();
    const std::size_t cols = std::max(block.table_align.size(),
                                      block.table_rows.empty() ? 0 : block.table_rows.front().size());
    if (cols == 0 || block.table_rows.empty()) return;
    const float col_w = width / static_cast<float>(cols);
    const float pad = 6.0f;
    const float font_size = metrics.body_font_size;
    const float line_h = line_height_for(font_size) + 5.0f;
    if (!ops_.empty()) cursor_y += 8.0f;
    for (std::size_t row_index = 0; row_index < block.table_rows.size(); ++row_index) {
        const auto& cells = block.table_rows[row_index];
        const std::size_t ops_start = ops_.size();
        float max_bottom = cursor_y + line_h + pad * 2.0f;
        for (std::size_t col = 0; col < cols; ++col) {
            const float cell_x = left + static_cast<float>(col) * col_w;
            const std::vector<Inline> empty;
            const std::vector<Inline>& inlines = col < cells.size() ? cells[col].inlines : empty;
            const float cell_bottom = layout_inlines(
                inlines, cell_x + pad, cell_x + pad, cell_x + col_w - pad,
                cursor_y + pad, font_size, line_h,
                row_index == 0 ? palette.heading : base_color,
                row_index == 0 ? static_cast<std::uint8_t>(kInlineBold) : 0);
            max_bottom = std::max(max_bottom, cell_bottom + pad);
        }
        const float row_h = std::max(18.0f, max_bottom - cursor_y);
        if (row_index == 0) {
            Op bg;
            bg.kind = Op::Kind::Fill;
            bg.x = left;
            bg.y = cursor_y;
            bg.w = width;
            bg.h = row_h;
            bg.color = palette.code_bg;
            ops_.insert(ops_.begin() + static_cast<std::ptrdiff_t>(ops_start), bg);
        }
        for (std::size_t col = 0; col <= cols; ++col) {
            Op line;
            line.kind = Op::Kind::Fill;
            line.x = left + static_cast<float>(col) * col_w;
            line.y = cursor_y;
            line.w = 1.0f;
            line.h = row_h;
            line.color = palette.border;
            ops_.push_back(line);
        }
        Op bottom;
        bottom.kind = Op::Kind::Fill;
        bottom.x = left;
        bottom.y = cursor_y + row_h - 1.0f;
        bottom.w = width;
        bottom.h = 1.0f;
        bottom.color = palette.border;
        ops_.push_back(bottom);
        cursor_y += row_h;
    }
    cursor_y += metrics.paragraph_gap;
}

void MarkdownDocument::layout_block(const Block& block, float left, float width, float& cursor_y,
                                    glm::vec4 base_color)
{
    const MarkdownPalette palette = markdown_palette();
    const MarkdownMetrics metrics = markdown_metrics();

    switch (block.kind) {
        case BlockKind::Heading: {
            static constexpr std::array<float, 6> kSizes = {34.0f, 28.0f, 23.0f, 20.0f, 18.0f, 16.0f};
            static constexpr std::array<float, 6> kTop = {18.0f, 24.0f, 20.0f, 16.0f, 14.0f, 12.0f};
            static constexpr std::array<float, 6> kBottom = {12.0f, 10.0f, 8.0f, 6.0f, 5.0f, 4.0f};
            const int index = std::clamp(block.level - 1, 0, 5);
            if (!ops_.empty()) cursor_y += kTop[static_cast<std::size_t>(index)];
            const float size = kSizes[static_cast<std::size_t>(index)];
            const float line_h = line_height_for(size) + 6.0f;
            const float end_y = layout_inlines(block.inlines, left, left, left + width, cursor_y,
                                               size, line_h, palette.heading, kInlineBold);
            cursor_y = end_y + kBottom[static_cast<std::size_t>(index)];
            if (block.level <= 2) {
                Op rule;
                rule.kind = Op::Kind::Rule;
                rule.x = left;
                rule.y = cursor_y - 5.0f;
                rule.w = width;
                rule.h = 1.0f;
                rule.color = palette.border;
                ops_.push_back(rule);
                cursor_y += 2.0f;
            }
            break;
        }
        case BlockKind::Paragraph: {
            const float line_h = line_height_for(metrics.body_font_size) + 7.0f;
            cursor_y = layout_inlines(block.inlines, left, left, left + width, cursor_y,
                                      metrics.body_font_size, line_h, base_color, 0);
            cursor_y += metrics.paragraph_gap;
            break;
        }
        case BlockKind::CodeBlock: {
            const float text_width_limit = std::max(24.0f, width - metrics.code_padding * 2.0f);
            const std::vector<std::string> lines =
                wrap_code(block.code, text_width_limit, metrics.code_font_size);
            const float font_line_h = line_height_for(metrics.code_font_size);
            const float code_line_h = font_line_h + 5.0f;
            const float block_h =
                metrics.code_padding * 2.0f + static_cast<float>(lines.size()) * code_line_h;
            if (!ops_.empty()) cursor_y += 4.0f;

            Op bg;
            bg.kind = Op::Kind::Fill;
            bg.x = left;
            bg.y = cursor_y;
            bg.w = width;
            bg.h = block_h;
            bg.color = palette.code_bg;
            ops_.push_back(bg);
            Op frame;
            frame.kind = Op::Kind::Frame;
            frame.x = left;
            frame.y = cursor_y;
            frame.w = width;
            frame.h = block_h;
            frame.color = palette.code_border;
            ops_.push_back(frame);

            float line_y = cursor_y + metrics.code_padding;
            for (const std::string& line : lines) {
                if (!line.empty()) {
                    Op text;
                    text.kind = Op::Kind::Text;
                    text.x = left + metrics.code_padding;
                    text.y = line_y + (code_line_h - font_line_h) * 0.5f;
                    text.w = text_width(line, metrics.code_font_size);
                    text.h = font_line_h;
                    text.color = palette.code_text;
                    text.text = line;
                    text.font_size = metrics.code_font_size;
                    ops_.push_back(std::move(text));
                }
                line_y += code_line_h;
            }
            cursor_y += block_h + metrics.paragraph_gap;
            break;
        }
        case BlockKind::BlockQuote: {
            const float start_y = cursor_y;
            const std::size_t bar_index = ops_.size();
            Op bar;
            bar.kind = Op::Kind::Fill;
            bar.x = left;
            bar.y = start_y;
            bar.w = metrics.quote_bar_width;
            bar.h = 4.0f;
            bar.color = palette.quote_bar;
            ops_.push_back(bar);
            const float inner_left = left + metrics.quote_indent;
            const float inner_width = std::max(8.0f, width - metrics.quote_indent);
            layout_blocks(block.children, inner_left, inner_width, cursor_y, palette.quote_text);
            ops_[bar_index].h = std::max(4.0f, cursor_y - start_y - metrics.paragraph_gap);
            break;
        }
        case BlockKind::List: {
            const float line_h = line_height_for(metrics.body_font_size) + 7.0f;
            for (const ListItem& item : block.items) {
                const float indent = static_cast<float>(item.indent) * 6.0f;
                const float marker_x = left + std::min(indent, width * 0.3f);
                float marker_width = 4.0f;
                if (item.task) {
                    marker_width = 14.0f;
                    const float box = 12.0f;
                    Op frame;
                    frame.kind = Op::Kind::Frame;
                    frame.x = marker_x;
                    frame.y = cursor_y + (line_h - box) * 0.5f;
                    frame.w = box;
                    frame.h = box;
                    frame.color = palette.accent;
                    ops_.push_back(frame);
                    if (item.checked) {
                        Op check;
                        check.kind = Op::Kind::Fill;
                        check.x = frame.x + 2.0f;
                        check.y = frame.y + 2.0f;
                        check.w = box - 4.0f;
                        check.h = box - 4.0f;
                        check.color = palette.accent;
                        ops_.push_back(check);
                    }
                } else if (item.ordered) {
                    const std::string label = std::to_string(item.number) + ".";
                    marker_width = text_width(label, metrics.body_font_size);
                    Op marker;
                    marker.kind = Op::Kind::Text;
                    marker.x = marker_x;
                    marker.y = cursor_y + (line_h - line_height_for(metrics.body_font_size)) * 0.5f;
                    marker.w = marker_width;
                    marker.h = line_height_for(metrics.body_font_size);
                    marker.color = palette.accent;
                    marker.text = label;
                    marker.font_size = metrics.body_font_size;
                    ops_.push_back(std::move(marker));
                } else {
                    Op bullet;
                    bullet.kind = Op::Kind::Fill;
                    bullet.x = marker_x;
                    bullet.y = cursor_y + line_h * 0.5f - 2.0f;
                    bullet.w = 4.0f;
                    bullet.h = 4.0f;
                    bullet.color = palette.accent;
                    ops_.push_back(bullet);
                }
                const float text_x = marker_x + marker_width + 10.0f;
                const float right_x = left + width;
                cursor_y = layout_inlines(item.inlines, text_x, text_x, right_x, cursor_y,
                                          metrics.body_font_size, line_h, base_color, 0);
                cursor_y += metrics.list_item_gap;
            }
            cursor_y += metrics.list_bottom_gap;
            break;
        }
        case BlockKind::Rule: {
            if (!ops_.empty()) cursor_y += 6.0f;
            Op rule;
            rule.kind = Op::Kind::Fill;
            rule.x = left;
            rule.y = cursor_y;
            rule.w = width;
            rule.h = 1.0f;
            rule.color = palette.border;
            ops_.push_back(rule);
            cursor_y += 1.0f + metrics.heading_gap;
            break;
        }
        case BlockKind::Table: {
            layout_table(block, left, width, cursor_y, base_color);
            break;
        }
    }
}

void MarkdownDocument::rebuild_layout(float width)
{
    ops_.clear();
    layout_width_ = std::max(1.0f, width);
    layout_dirty_ = false;

    const MarkdownPalette palette = markdown_palette();
    const MarkdownMetrics metrics = markdown_metrics();

    const float gutter = metrics.window_gutter;
    const float max_w = metrics.max_content_width;
    const float content_w = std::min(max_w, std::max(120.0f, layout_width_ - gutter * 2.0f));
    const float content_x = (layout_width_ - content_w) * 0.5f;
    float cursor_y = metrics.content_top_padding;

    layout_blocks(document_.blocks, content_x, content_w, cursor_y, palette.text);
    layout_height_ = std::max(1.0f, cursor_y + metrics.content_bottom_padding);

    Op background;
    background.kind = Op::Kind::Fill;
    background.x = 0.0f;
    background.y = 0.0f;
    background.w = layout_width_;
    background.h = layout_height_;
    background.color = palette.window_bg;
    ops_.insert(ops_.begin(), std::move(background));
}

glm::vec2 MarkdownDocument::measure(glm::vec2 constraints)
{
    float width = constraints.x;
    if (!(width > 1.0f) || width > 100000.0f) width = 820.0f;
    if (layout_dirty_ || std::fabs(width - layout_width_) > 0.5f) {
        rebuild_layout(width);
    }
    return {width, layout_height_};
}

void MarkdownDocument::arrange(xel::ui::Rect slot)
{
    set_geometry(slot);
    if (layout_dirty_ || std::fabs(slot.size.x - layout_width_) > 0.5f) {
        rebuild_layout(slot.size.x);
    }
}

void MarkdownDocument::paint(xel::ui::PaintContext& ctx) const
{
    if (ops_.empty()) return;
    xel::graphics::DrawList& list = ctx.list;
    xel::graphics::FontAtlas* atlas = font_atlas();
    for (const Op& op : ops_) {
        const float x = bounds_.pos.x + op.x;
        const float y = bounds_.pos.y + op.y;
        switch (op.kind) {
            case Op::Kind::Fill:
                fill_rect(list, {{x, y}, {op.w, op.h}}, op.color);
                break;
            case Op::Kind::Frame:
                frame_rect(list, {{x, y}, {op.w, op.h}}, op.color);
                break;
            case Op::Kind::Rule:
                fill_rect(list, {{x, y}, {op.w, std::max(1.0f, op.h)}}, op.color);
                break;
            case Op::Kind::Image:
                if (xel::graphics::is_valid_texture_handle(op.texture)) {
                    xel::graphics::draw_sprite(list, op.texture, {x, y, op.w, op.h},
                                               {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f});
                } else {
                    fill_rect(list, {{x, y}, {op.w, op.h}}, markdown_palette().code_bg);
                    frame_rect(list, {{x, y}, {op.w, op.h}}, markdown_palette().border);
                    if (atlas != nullptr && !op.text.empty()) {
                        atlas->append_text(list, x + 8.0f, y + 8.0f, 14.0f, op.text,
                                           markdown_palette().muted);
                    }
                }
                break;
            case Op::Kind::Text:
                if (atlas == nullptr || op.text.empty()) break;
                {
                    const glm::vec4 clip = list.current_clip();
                    const xel::graphics::TextClip text_clip{
                        clip.x, clip.y, clip.x + clip.z, clip.y + clip.w};
                    atlas->append_text(list, x, y, op.font_size, op.text, op.color, text_clip);
                    if (op.flags & kInlineBold) {
                        atlas->append_text(list, x + 1.0f, y, op.font_size, op.text, op.color,
                                           text_clip);
                    }
                }
                break;
        }
    }
}

MarkdownScreen::MarkdownScreen(std::unique_ptr<MarkdownDocument> document, std::string file_name)
: file_name_(std::move(file_name))
{
    set_fill(true, true);
    set_preferred_size({0.0f, 0.0f});

    auto scroll = std::make_unique<xel::ui::ScrollView>();
    scroll_ = scroll.get();
    scroll_->set_axis(xel::ui::ScrollView::Axis::Vertical);
    scroll_->set_scrollbar_visibility(xel::ui::ScrollbarVisibility::Auto);
    scroll_->set_scrollbar_fade_duration(0.2f);
    scroll_->set_scrollbar_fade_delay(0.5f);
    add(std::move(scroll));
    scroll_->set_content(std::move(document));
}

void MarkdownScreen::arrange(xel::ui::Rect slot)
{
    set_geometry(slot);
    if (scroll_ != nullptr) {
        const float header = markdown_metrics().header_height;
        scroll_->arrange({{slot.pos.x, slot.pos.y + header},
                          {slot.size.x, std::max(0.0f, slot.size.y - header)}});
    }
}

void MarkdownScreen::paint(xel::ui::PaintContext& ctx) const
{
    const MarkdownPalette palette = markdown_palette();
    const MarkdownMetrics metrics = markdown_metrics();
    xel::graphics::DrawList& list = ctx.list;

    const xel::ui::Rect bounds = {{bounds_.pos.x, bounds_.pos.y}, bounds_.size};
    fill_rect(list, bounds, palette.window_bg);
    const xel::ui::Rect header = {{bounds_.pos.x, bounds_.pos.y},
                                  {bounds_.size.x, metrics.header_height}};
    fill_rect(list, header, palette.header_bg);
    fill_rect(list, {{header.left(), header.bottom() - 1.0f}, {header.size.x, 1.0f}},
              palette.border);

    if (auto* atlas = font_atlas()) {
        const float font_line_h = std::max(atlas->line_height(metrics.header_font_size),
                                           metrics.header_font_size);
        const float text_y = header.top() + (header.size.y - font_line_h) * 0.5f;
        const xel::ui::Rect icon{{header.left() + 16.0f, header.top() + (header.size.y - 8.0f) * 0.5f},
                                 {8.0f, 8.0f}};
        fill_rect(list, icon, palette.accent);
        const float name_x = icon.right() + 10.0f;
        const xel::graphics::TextClip header_clip{
            header.left(), header.top(), header.right(), header.bottom()};
        atlas->append_text(list, name_x, text_y, metrics.header_font_size, file_name_,
                           palette.text, header_clip);
        const std::string_view tag = "Markdown";
        const float tag_w = atlas->measure(tag, metrics.header_font_size).x;
        atlas->append_text(list, header.right() - 16.0f - tag_w, text_y,
                           metrics.header_font_size, tag, palette.muted, header_clip);
    }

    if (scroll_ != nullptr) {
        list.push_clip({bounds.pos.x, bounds.pos.y + metrics.header_height,
                        bounds.size.x, std::max(0.0f, bounds.size.y - metrics.header_height)});
        scroll_->append_to(list);
        list.pop_clip();
    }
}
} // namespace md
