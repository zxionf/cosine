// markdown_viewer：直角主题的极简 Markdown 阅读器
//
// 解析：ATX 标题 / 段落 / 粗体斜体 / 行内代码 / 链接 / 删除线 / 列表 / 任务列表 / 表格 / 图片 / 基础 HTML / 引用 / 代码块 / 分割线
// 渲染：FontAtlas 度量 + DrawList + ScrollView Overlay 滚动条
//
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_MARKDOWN_FILE=路径 打开文件；COSINE_MARKDOWN_SELFTEST=1 纯 CPU 自测

#include "markdown.hpp"
#include "markdown_theme.hpp"
#include "markdown_view.hpp"

#include "platform/asset_path.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "xel_application.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace
{
std::string base_name(const std::string& path)
{
    const std::size_t pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

bool read_file(const std::string& path, std::string& out)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad()) return false;
    out = buffer.str();
    return true;
}

bool has_inline_flag(const std::vector<md::Inline>& inlines, std::uint8_t flag)
{
    for (const md::Inline& run : inlines) {
        if ((run.flags & flag) != 0) return true;
    }
    return false;
}

bool run_self_test()
{
    bool ok = true;
    const auto expect = [&ok](bool condition, const char* name) {
        if (!condition) {
            std::fprintf(stderr, "markdown self-test failed: %s\n", name);
            ok = false;
        }
    };

    const md::Document sample = md::parse_markdown(md::sample_markdown());
    bool has_h1 = false;
    bool has_h3 = false;
    bool has_paragraph = false;
    bool has_code = false;
    bool has_quote = false;
    bool has_list = false;
    bool has_rule = false;
    bool has_table = false;
    bool has_task = false;
    for (const md::Block& block : sample.blocks) {
        switch (block.kind) {
            case md::BlockKind::Heading:
                if (block.level == 1) has_h1 = true;
                if (block.level == 3) has_h3 = true;
                break;
            case md::BlockKind::Paragraph: has_paragraph = true; break;
            case md::BlockKind::CodeBlock:
                if (block.language == "cpp" && block.code.find("print \"hello markdown\";") !=
                                                std::string::npos) {
                    has_code = true;
                }
                break;
            case md::BlockKind::BlockQuote:
                if (!block.children.empty()) has_quote = true;
                break;
            case md::BlockKind::List:
                if (block.items.size() >= 3) has_list = true;
                for (const md::ListItem& item : block.items) {
                    if (item.task && item.checked) has_task = true;
                }
                break;
            case md::BlockKind::Rule: has_rule = true; break;
            case md::BlockKind::Table:
                if (block.table_rows.size() >= 4 && block.table_align.size() == 3 &&
                    block.table_align[1] == 1 && block.table_align[2] == 2) {
                    has_table = true;
                }
                break;
        }
    }
    expect(has_h1 && has_h3, "sample headings");
    expect(has_paragraph, "sample paragraph");
    expect(has_code, "sample fenced code");
    expect(has_quote, "sample blockquote");
    expect(has_list, "sample list");
    expect(has_rule, "sample rule");
    expect(has_table, "sample table");
    expect(has_task, "sample task list");

    const md::Document inline_doc = md::parse_markdown(
        "**bold** *italic* `code` [link](https://example.com) ~~strike~~");
    expect(!inline_doc.blocks.empty(), "inline paragraph");
    if (!inline_doc.blocks.empty()) {
        const auto& runs = inline_doc.blocks.front().inlines;
        expect(has_inline_flag(runs, md::kInlineBold), "inline bold");
        expect(has_inline_flag(runs, md::kInlineItalic), "inline italic");
        expect(has_inline_flag(runs, md::kInlineCode), "inline code");
        expect(has_inline_flag(runs, md::kInlineLink), "inline link");
        expect(has_inline_flag(runs, md::kInlineStrike), "inline strike");
        bool has_url = false;
        for (const md::Inline& run : runs) {
            if ((run.flags & md::kInlineLink) && run.url == "https://example.com") has_url = true;
        }
        expect(has_url, "inline link url");
    }

    const md::Document list_doc = md::parse_markdown(
        "1. one\n2. two\n   - nested a\n   - nested b\n");
    expect(list_doc.blocks.size() == 1, "list block count");
    if (list_doc.blocks.size() == 1) {
        const auto& items = list_doc.blocks.front().items;
        expect(items.size() == 4, "list item count");
        if (items.size() == 4) {
            expect(items[0].ordered && items[0].number == 1, "ordered list first");
            expect(!items[2].ordered && items[2].indent == 3, "nested unordered item");
        }
    }

    const md::Document quote_doc = md::parse_markdown("> outer\n>> inner\n");
    expect(quote_doc.blocks.size() == 1, "quote block count");
    if (quote_doc.blocks.size() == 1) {
        bool nested = false;
        for (const md::Block& child : quote_doc.blocks.front().children) {
            if (child.kind == md::BlockKind::BlockQuote) nested = true;
        }
        expect(nested, "nested quote block");
    }

    // 基础 HTML 与图片解析
    const md::Document html_doc =
        md::parse_markdown("<p>a <b>bold</b> <i>it</i> <code>c</code> <a href=\"u\">l</a><br>b</p>\n\n![alt](img.png)");
    bool html_bold = false;
    bool html_italic = false;
    bool html_code = false;
    bool html_link = false;
    bool html_break = false;
    bool html_image = false;
    for (const md::Block& block : html_doc.blocks) {
        for (const md::Inline& run : block.inlines) {
            if (run.flags & md::kInlineBold) html_bold = true;
            if (run.flags & md::kInlineItalic) html_italic = true;
            if (run.flags & md::kInlineCode) html_code = true;
            if ((run.flags & md::kInlineLink) && run.url == "u") html_link = true;
            if (run.flags & md::kInlineBreak) html_break = true;
            if ((run.flags & md::kInlineImage) && run.url == "img.png" && run.text == "alt") {
                html_image = true;
            }
        }
    }
    expect(html_bold && html_italic && html_code && html_link && html_break,
           "inline html tags and br");
    expect(html_image, "markdown and html image inline");

    const md::Document escape_doc = md::parse_markdown("\\*literal\\*");
    bool literal_ok = false;
    if (!escape_doc.blocks.empty()) {
        const auto& runs = escape_doc.blocks.front().inlines;
        literal_ok = runs.size() == 1 && runs.front().text == "*literal*" && runs.front().flags == 0;
    }
    expect(literal_ok, "escaped stars");

    // 无窗口时也能跑布局：验证宽度响应和高度计算
    md::MarkdownDocument layout_doc(md::parse_markdown(md::sample_markdown()));
    const glm::vec2 wide = layout_doc.measure({1120.0f, 100000.0f});
    expect(wide.x == 1120.0f && wide.y > 500.0f, "layout wide size");
    const glm::vec2 narrow = layout_doc.measure({600.0f, 100000.0f});
    expect(narrow.x == 600.0f && narrow.y > wide.y, "layout narrow wraps taller");

    // 图片加载器回调与表格/任务列表布局
    md::MarkdownDocument table_doc(md::parse_markdown(
        "| A | B |\n| --- | ---: |\n| 1 | 2 |\n\n- [x] done\n\n![img](x.png)"));
    table_doc.set_image_loader([](const std::string&) {
        return md::ImageResource{xel::graphics::make_texture_handle(xel::graphics::kFirstImageSlot, 0),
                                 64.0f, 32.0f};
    });
    const glm::vec2 table_size = table_doc.measure({700.0f, 100000.0f});
    expect(table_size.y > 40.0f && table_doc.image_op_count() == 1, "table task image layout");

    if (ok) std::printf("markdown self-test: ok\n");
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    if (const char* env = std::getenv("COSINE_MARKDOWN_SELFTEST")) {
        if (env[0] != '\0' && env[0] != '0') {
            return run_self_test() ? 0 : 1;
        }
    }

    try {
        std::string source_path;
        if (argc > 1 && argv[1] != nullptr && argv[1][0] != '\0') {
            source_path = argv[1];
        } else if (const char* env_file = std::getenv("COSINE_MARKDOWN_FILE")) {
            if (env_file[0] != '\0') source_path = env_file;
        }

        std::string text;
        std::string file_name = "sample.md";
        if (!source_path.empty()) {
            if (read_file(source_path, text)) {
                file_name = base_name(source_path);
            } else {
                std::fprintf(stderr, "markdown_viewer: cannot read %s, using sample\n",
                             source_path.c_str());
                text.clear();
            }
        }
        if (text.empty()) {
            text = md::sample_markdown();
            if (source_path.empty()) file_name = "sample.md";
        }

        md::Document document = md::parse_markdown(text);

        xel::Application::Options options;
        options.width = 1120;
        options.height = 760;
        options.title = "markdown_viewer - " + file_name;
        xel::Application app{options};
        app.ui().set_theme(md::markdown_ui_theme());

        const std::filesystem::path base_dir = source_path.empty()
            ? std::filesystem::current_path()
            : std::filesystem::path(source_path).parent_path();
        auto images = std::make_shared<std::unordered_map<std::string, md::ImageResource>>();
        auto doc_view = std::make_unique<md::MarkdownDocument>(std::move(document));
        doc_view->set_image_loader([&app, base_dir, images](const std::string& source) {
            const std::filesystem::path raw(source);
            std::filesystem::path resolved = raw.is_absolute() ? raw : (base_dir / raw);
            resolved = resolved.lexically_normal();
            std::error_code ec;
            if (!std::filesystem::exists(resolved, ec)) {
                std::string relative = source;
                if (relative.rfind("assets/", 0) == 0) relative.erase(0, 7);
                const auto asset = xel::backend::find_asset(relative);
                if (asset.found) resolved = asset.path;
            }
            const std::string key = resolved.string();
            if (const auto it = images->find(key); it != images->end()) return it->second;
            md::ImageResource resource;
            int width = 0;
            int height = 0;
            int channels = 0;
            stbi_uc* pixels = stbi_load(key.c_str(), &width, &height, &channels, STBI_rgb_alpha);
            if (pixels != nullptr && width > 0 && height > 0) {
                const xel::graphics::TextureHandle handle = app.gfx().create_texture(
                    static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), pixels,
                    xel::graphics::TextureFormat::Srgb, xel::graphics::TextureWrap::Clamp,
                    xel::graphics::texture_filter_for(xel::graphics::TextureUsage::Picture));
                if (xel::graphics::is_valid_texture_handle(handle)) {
                    resource.texture = handle;
                    resource.width = static_cast<float>(width);
                    resource.height = static_cast<float>(height);
                }
            }
            if (pixels != nullptr) stbi_image_free(pixels);
            (*images)[key] = resource;
            return resource;
        });
        auto screen = std::make_unique<md::MarkdownScreen>(std::move(doc_view), file_name);
        md::MarkdownScreen* screen_ptr = screen.get();
        app.ui().root().add(std::move(screen));
        app.ui().set_focus(screen_ptr->scroll_view());

        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            if (png[0] != '\0') {
                app.ui().tick(1.0f / 60.0f);
                if (const char* scroll_env = std::getenv("COSINE_MARKDOWN_SCROLL")) {
                    const float offset = static_cast<float>(std::atof(scroll_env));
                    if (offset > 0.0f && screen_ptr->scroll_view() != nullptr) {
                        screen_ptr->scroll_view()->set_scroll_offset({0.0f, offset});
                        app.ui().tick(1.0f / 60.0f);
                    }
                }
                const bool ok = app.save_png(png, 1120, 760);
                std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                return ok ? 0 : 1;
            }
        }
        return app.run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "markdown_viewer fatal: %s\n", error.what());
        return 1;
    }
}
