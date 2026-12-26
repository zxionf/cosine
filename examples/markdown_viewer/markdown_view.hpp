#pragma once

#include "markdown.hpp"
#include "markdown_theme.hpp"

#include "ui/node.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xel::ui
{
class ScrollView;
}

namespace md
{
class MarkdownDocument : public xel::ui::Node
{
public:
    explicit MarkdownDocument(Document document);

    void set_document(Document document);
    const Document& document() const { return document_; }

    glm::vec2 measure(glm::vec2 constraints) override;
    void arrange(xel::ui::Rect slot) override;
    void paint(xel::ui::PaintContext& ctx) const override;
    bool hit_testable() const override { return false; }

private:
    struct Op
    {
        enum class Kind
        {
            Fill,
            Frame,
            Text,
            Rule,
        };

        Kind kind = Kind::Text;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
        std::string text;
        float font_size = 16.0f;
        std::uint8_t flags = 0;
    };

    float text_width(std::string_view text, float size) const;
    float line_height_for(float size) const;
    void rebuild_layout(float width);
    void layout_blocks(const std::vector<Block>& blocks, float left, float width, float& cursor_y,
                       glm::vec4 base_color);
    void layout_block(const Block& block, float left, float width, float& cursor_y,
                      glm::vec4 base_color);
    float layout_inlines(const std::vector<Inline>& inlines, float first_x, float cont_x,
                         float right_x, float start_y, float font_size, float line_h,
                         glm::vec4 base_color, std::uint8_t base_flags);
    std::vector<std::string> wrap_code(std::string_view code, float max_width,
                                       float font_size) const;

    Document document_;
    std::vector<Op> ops_;
    float layout_width_ = -1.0f;
    float layout_height_ = 1.0f;
    bool layout_dirty_ = true;
};

class MarkdownScreen : public xel::ui::Node
{
public:
    MarkdownScreen(std::unique_ptr<MarkdownDocument> document, std::string file_name);

    xel::ui::ScrollView* scroll_view() const { return scroll_; }
    std::string_view semantics_label() const override { return file_name_; }
    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Panel; }
    bool hit_testable() const override { return false; }
    xel::ui::Node::Overflow overflow() const override { return xel::ui::Node::Overflow::Clip; }

    void arrange(xel::ui::Rect slot) override;
    void paint(xel::ui::PaintContext& ctx) const override;

private:
    xel::ui::ScrollView* scroll_ = nullptr;
    std::string file_name_;
};
} // namespace md
