// code_editor：直角主题的极简 XEL 代码编辑器
//
// 单文件编辑：行号/当前行/选区/语法高亮/撤销重做/剪贴板/文件读写
// 主题规则：所有控件圆角为 0 1px crisp 描边 无阴影无渐变
//
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟；COSINE_EXPORT_PNG=路径 离屏导出
//           COSINE_EDITOR_SELFTEST=1 只跑 TextBuffer/高亮/多页签/搜索/IME 自测 不创建窗口
//           COSINE_EDITOR_AUTOTEST=1 真实窗口键鼠/IME/搜索替换/多页签自动化冒烟

#include "code_view.hpp"
#include "platform_io.hpp"
#include "rect_theme.hpp"
#include "text_buffer.hpp"
#include "xel_highlighter.hpp"

#include "xel_application.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>

namespace
{
bool run_self_test()
{
    bool ok = true;
    const auto expect = [&ok](bool condition, const char* name) {
        if (!condition) {
            std::fprintf(stderr, "self-test failed: %s\n", name);
            ok = false;
        }
    };

    code_editor::TextBuffer buffer;
    buffer.set_text("alpha\nbeta");
    expect(buffer.line_count() == 2, "line_count");
    expect(buffer.text() == "alpha\nbeta", "set_text roundtrip");
    buffer.insert_text("X");
    expect(buffer.text() == "Xalpha\nbeta", "insert at start");
    expect(buffer.dirty(), "insert marks dirty");
    expect(buffer.undo(), "undo available");
    expect(buffer.text() == "alpha\nbeta", "undo restores text");
    expect(!buffer.dirty(), "undo restores dirty");
    expect(buffer.redo(), "redo available");
    expect(buffer.text() == "Xalpha\nbeta", "redo restores text");

    buffer.select_all();
    buffer.insert_text("中文\n  row");
    expect(buffer.line_count() == 2, "multi-line insert lines");
    expect(buffer.line(0) == "中文", "utf8 insert line 0");
    expect(buffer.line(1) == "  row", "multi-line insert line 1");
    expect(buffer.cursor() == (code_editor::Cursor{1, 5}), "cursor after multi-line insert");

    buffer.set_text("  foo");
    buffer.set_cursor({0, 5}, false);
    buffer.insert_newline_auto_indent();
    expect(buffer.line_count() == 2, "auto indent line count");
    expect(buffer.line(1) == "  ", "auto indent copies leading spaces");
    expect(buffer.cursor() == (code_editor::Cursor{1, 2}), "cursor after auto indent");
    buffer.insert_indent(4);
    expect(buffer.line(1) == "      ", "indent inserts spaces");

    buffer.set_text("ab\ncd");
    buffer.set_cursor({0, 2}, false);
    buffer.backspace();
    expect(buffer.text() == "a\ncd", "backspace joins lines");
    buffer.set_cursor({0, 1}, false);
    buffer.delete_forward();
    expect(buffer.text() == "acd", "delete joins lines");
    expect(buffer.undo(), "undo delete");
    expect(buffer.text() == "a\ncd", "undo restores second line");
    expect(buffer.undo(), "undo backspace");
    expect(buffer.text() == "ab\ncd", "undo restores first line");
    expect(buffer.redo(), "redo backspace");
    expect(buffer.redo(), "redo delete");

    buffer.set_text("one\ntwo\nthree");
    expect(buffer.has_selection() == false, "no initial selection");
    buffer.set_cursor({0, 1}, false);
    buffer.set_cursor({1, 2}, true);
    expect(buffer.selection_text() == "ne\ntw", "selection spans lines");
    buffer.backspace();
    expect(buffer.text() == "oo\nthree", "backspace removes selection");

    const auto line = std::string_view("var orange = 10; // class");
    const auto spans = code_editor::highlight_xel_line(line);
    bool has_var = false;
    bool has_number = false;
    bool has_comment = false;
    bool has_string = false;
    bool has_clock = false;
    for (const auto& span : spans) {
        const std::string_view text = line.substr(span.start, span.end - span.start);
        if (text == "var" && span.kind == code_editor::TokenKind::Keyword) has_var = true;
        if (text == "10" && span.kind == code_editor::TokenKind::Number) has_number = true;
        if (text == "// class" && span.kind == code_editor::TokenKind::Comment) has_comment = true;
    }
    expect(has_var && has_number && has_comment, "highlight keyword/number/comment");
    const auto string_spans = code_editor::highlight_xel_line("print \"hi\" + clock();");
    for (const auto& span : string_spans) {
        const std::string_view text =
            std::string_view("print \"hi\" + clock();").substr(span.start, span.end - span.start);
        if (text == "\"hi\"" && span.kind == code_editor::TokenKind::String) has_string = true;
        if (text == "clock" && span.kind == code_editor::TokenKind::Builtin) has_clock = true;
    }
    expect(has_string && has_clock, "highlight string/builtin");

    // 编辑器节点级：自动缩进 / Tab / 撤销重做 / 工具栏保存
    const std::string temp_path =
        (std::filesystem::temp_directory_path() / "cosine_code_editor_selftest.xel").string();
    expect(code_editor::write_text_file(temp_path, "abc"), "write temp file");
    code_editor::CodeEditor editor;
    std::string load_error;
    expect(editor.load_file(temp_path, &load_error), "editor load_file");
    editor.arrange({{0.0f, 0.0f}, {1120.0f, 760.0f}});
    editor.set_focused(true);
    editor.buffer().set_cursor({0, 0}, false);
    expect(editor.on_char(U'X'), "editor on_char");
    expect(editor.buffer().text() == "Xabc", "editor inserts at start");
    expect(editor.buffer().dirty(), "editor dirty after insert");
    expect(editor.on_key_down(xel::event::KeyCode::Z, xel::event::Modifier::Control),
           "editor undo key");
    expect(editor.buffer().text() == "abc", "editor undo restores");
    expect(editor.on_key_down(xel::event::KeyCode::Y, xel::event::Modifier::Control),
           "editor redo key");
    expect(editor.buffer().text() == "Xabc", "editor redo restores");

    editor.buffer().set_text("  abc");
    editor.buffer().set_cursor({0, 5}, false);
    expect(editor.on_key_down(xel::event::KeyCode::Enter, xel::event::Modifier::None),
           "editor enter key");
    expect(editor.buffer().text() == "  abc\n  ", "editor auto indent enter");
    expect(editor.handle_tab_key(xel::event::Modifier::None), "editor tab key");
    expect(editor.buffer().text() == "  abc\n      ", "editor tab inserts spaces");

    // 保存按钮命中：拖到 (188,21) 后点击 应写回原文件并清脏
    editor.buffer().set_text("Xabc");
    expect(editor.on_mouse_down({188.0f, 21.0f}, 0), "editor save mouse down");
    expect(editor.on_mouse_up({188.0f, 21.0f}, 0), "editor save mouse up");
    expect(editor.on_click({188.0f, 21.0f}, 0), "editor save click");
    std::string saved;
    expect(code_editor::read_text_file(temp_path, saved), "read saved file");
    expect(saved == "Xabc", "save button writes file");
    expect(!editor.buffer().dirty(), "save clears dirty flag");

    // 多页签 / 搜索替换 / IME preedit-commit
    code_editor::TextBuffer search_buffer("foo bar foo");
    expect(search_buffer.find_next("foo", false) && search_buffer.selection_text() == "foo",
           "find_next selects first match");
    expect(search_buffer.find_next("foo", false) && search_buffer.selection_start().col == 8,
           "find_next advances to second match");
    expect(search_buffer.replace_selection("XYZ") && search_buffer.text() == "foo bar XYZ",
           "replace_selection replaces match");

    code_editor::CodeEditor multi;
    multi.arrange({{0.0f, 0.0f}, {1120.0f, 760.0f}});
    multi.set_focused(true);
    expect(multi.tab_count() == 1, "initial tab count");
    multi.new_tab();
    expect(multi.tab_count() == 2, "new_tab adds tab");
    expect(multi.on_char(U's') && multi.on_char(U'e') && multi.on_char(U'c'),
           "type in second tab");
    multi.switch_tab(0);
    expect(multi.buffer().text().find("class Card") != std::string::npos, "switch back to sample tab");
    multi.switch_tab(1);
    expect(multi.buffer().text() == "sec", "second tab keeps its text");
    multi.close_tab(1);
    expect(multi.tab_count() == 1, "close_tab removes tab");

    code_editor::CodeEditor edit2;
    edit2.arrange({{0.0f, 0.0f}, {1120.0f, 760.0f}});
    edit2.set_focused(true);
    edit2.buffer().set_text("alpha beta alpha");
    edit2.buffer().set_cursor({0, 0}, false);
    edit2.open_search(false);
    for (const char ch : std::string("alpha")) edit2.on_char(static_cast<unsigned char>(ch));
    expect(edit2.find_next_match(false) && edit2.buffer().selection_text() == "alpha",
           "search finds alpha");
    edit2.open_search(true);
    expect(edit2.on_key_down(xel::event::KeyCode::Tab, xel::event::Modifier::None),
           "tab moves to replace field");
    for (const char ch : std::string("omega")) edit2.on_char(static_cast<unsigned char>(ch));
    expect(edit2.on_key_down(xel::event::KeyCode::Enter, xel::event::Modifier::None),
           "replace one key");
    expect(edit2.buffer().text() == "omega beta alpha", "replace one changes first match");
    edit2.close_search();

    xel::ui::input::Event preedit = xel::ui::input::Event::ime_preedit("ni");
    expect(edit2.on_event(preedit) && edit2.preedit() == "ni" && edit2.composing(),
           "ime preedit event");
    xel::ui::input::Event commit = xel::ui::input::Event::ime_commit("你");
    expect(edit2.on_event(commit) && edit2.preedit().empty() &&
               edit2.buffer().text().find("你") != std::string::npos,
           "ime commit inserts text");

    if (ok) std::printf("code_editor self-test: ok\n");
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    if (const char* env = std::getenv("COSINE_EDITOR_SELFTEST")) {
        if (env[0] != '\0' && env[0] != '0') {
            return run_self_test() ? 0 : 1;
        }
    }

    try {
        xel::Application::Options options;
        options.width = 1120;
        options.height = 760;
        options.title = "code_editor - XEL";
        xel::Application app{options};
        app.ui().set_theme(code_editor::rect_ui_theme());

        auto editor = std::make_unique<code_editor::CodeEditor>();
        code_editor::CodeEditor* editor_ptr = editor.get();
        editor_ptr->set_fill(true, true);
        app.ui().root().add(std::move(editor));
        app.ui().set_focus(editor_ptr);

        // Tab 在 EventRouter 里会先被焦点导航消费 这里截回给编辑器缩进
        app.ui().uisys().set_global_key_handler(
            [editor_ptr](const xel::event::InputEvent& event) {
                if (event.type == xel::event::InputEvent::Type::KeyDown &&
                    event.key == xel::event::KeyCode::Tab) {
                    return editor_ptr->handle_tab_key(event.mods);
                }
                return false;
            });

        std::string initial_path;
        if (argc > 1 && argv[1] != nullptr && argv[1][0] != '\0') {
            initial_path = argv[1];
        } else if (const char* env_file = std::getenv("COSINE_EDITOR_FILE")) {
            if (env_file[0] != '\0') initial_path = env_file;
        }
        if (!initial_path.empty()) {
            std::string error;
            if (!editor_ptr->load_file(initial_path, &error)) {
                editor_ptr->set_status(error, true);
            }
        }

        const char* autotest_env = std::getenv("COSINE_EDITOR_AUTOTEST");
        if (autotest_env != nullptr && autotest_env[0] != '\0' && autotest_env[0] != '0') {
            bool validated = false;
            bool failed = false;
            std::string failure;
            auto send_key = [&app](xel::event::KeyCode key,
                                   xel::event::Modifier mods = xel::event::Modifier::None) {
                xel::event::InputEvent event;
                event.type = xel::event::InputEvent::Type::KeyDown;
                event.key = key;
                event.mods = mods;
                app.ui().dispatch(event);
            };
            auto send_char = [&app](char32_t cp) {
                xel::event::InputEvent event;
                event.type = xel::event::InputEvent::Type::CharInput;
                event.codepoint = cp;
                app.ui().dispatch(event);
            };
            auto send_mouse = [&app](glm::vec2 pos) {
                xel::event::InputEvent down;
                down.type = xel::event::InputEvent::Type::MouseButtonDown;
                down.mouse_pos = pos;
                app.ui().dispatch(down);
                xel::event::InputEvent up = down;
                up.type = xel::event::InputEvent::Type::MouseButtonUp;
                app.ui().dispatch(up);
            };
            auto send_ime = [&app](xel::event::InputEvent::Type type, std::string text) {
                xel::event::InputEvent event;
                event.type = type;
                event.text = std::move(text);
                app.ui().dispatch(event);
            };
            const int code = app.run([&](float) {
                const std::uint32_t frame = app.current_frame_index();
                switch (frame) {
                    case 1: send_mouse({420.0f, 260.0f}); break;
                    case 2: send_key(xel::event::KeyCode::A, xel::event::Modifier::Control); break;
                    case 3: send_char(U'a'); send_char(U'b'); send_char(U'c'); break;
                    case 4: send_ime(xel::event::InputEvent::Type::ImePreedit, "ni"); break;
                    case 5: send_ime(xel::event::InputEvent::Type::ImeCommit, "你"); break;
                    case 6: send_key(xel::event::KeyCode::F, xel::event::Modifier::Control); break;
                    case 7: send_char(U'a'); send_char(U'b'); send_char(U'c'); break;
                    case 8: send_key(xel::event::KeyCode::Enter); break;
                    case 9: send_key(xel::event::KeyCode::Escape); break;
                    case 10: send_key(xel::event::KeyCode::H, xel::event::Modifier::Control); break;
                    case 11: send_key(xel::event::KeyCode::Tab); break;
                    case 12: send_char(U'X'); send_char(U'Y'); send_char(U'Z'); break;
                    case 13: send_key(xel::event::KeyCode::Enter); break;
                    case 14: send_key(xel::event::KeyCode::Escape); break;
                    case 15: send_key(xel::event::KeyCode::N, xel::event::Modifier::Control); break;
                    case 16: send_char(U's'); send_char(U'e'); send_char(U'c'); break;
                    case 17: send_key(xel::event::KeyCode::Tab, xel::event::Modifier::Control); break;
                    default: break;
                }
                if (frame == 19) {
                    validated = true;
                    if (editor_ptr->tab_count() != 2) {
                        failed = true;
                        failure = "tab count";
                    } else if (editor_ptr->buffer().text() != "XYZ你") {
                        failed = true;
                        failure = "buffer text: " + editor_ptr->buffer().text();
                    }
                    app.request_quit();
                }
            });
            if (!validated || failed) {
                std::fprintf(stderr, "code_editor real-window autotest failed: %s\n",
                             validated ? failure.c_str() : "not validated");
                return 1;
            }
            std::printf("code_editor real-window autotest: ok\n");
            return code;
        }

        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            if (png[0] != '\0') {
                app.ui().tick(1.0f / 60.0f);
                const bool ok = app.save_png(png, 1120, 760);
                std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                return ok ? 0 : 1;
            }
        }
        return app.run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "code_editor fatal: %s\n", error.what());
        return 1;
    }
}
