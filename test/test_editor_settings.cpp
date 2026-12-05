// 设置持久化：key=value 往返（含颜色/布局/字符串）。
#include "cosine/settings/settings_io.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>

int main()
{
    using namespace xel;

    editor::EditorSettings original;
    original.rounded_style = false;
    original.light_theme = true;
    original.ui_text_size = 18.0f;
    original.focus_policy = 2;
    original.density = 2;
    original.transition = 3;
    original.transition_custom_ms = 200.0f;
    original.scroll_mode = 1;
    original.pixel_snap = false;
    original.show_ruler = false;
    original.export_directory = "out/dir with spaces";
    original.recent_files = {"/tmp/a.cos", "/tmp/b.cos"};
    original.tree_width = 320.0f;
    original.property_width = 420.0f;
    original.timeline_ratio = 0.33f;

    const auto path = std::filesystem::temp_directory_path() / "cosine_settings_io_test.txt";
    assert(editor::save_settings(path, original));

    editor::EditorSettings loaded;
    assert(editor::load_settings(path, loaded));

    assert(loaded.rounded_style == original.rounded_style);
    assert(loaded.light_theme == original.light_theme);
    assert(loaded.ui_text_size == original.ui_text_size);
    assert(loaded.focus_policy == original.focus_policy);
    assert(loaded.density == original.density);
    assert(loaded.transition == original.transition);
    assert(loaded.transition_custom_ms == original.transition_custom_ms);
    assert(loaded.scroll_mode == original.scroll_mode);
    assert(loaded.pixel_snap == original.pixel_snap);
    assert(loaded.show_ruler == original.show_ruler);
    assert(loaded.export_directory == original.export_directory);
    assert(loaded.recent_files == original.recent_files);
    assert(loaded.tree_width == original.tree_width);
    assert(loaded.property_width == original.property_width);
    assert(loaded.timeline_ratio == original.timeline_ratio);

    // 缺失文件：返回 false，设置保持默认。
    std::error_code ec;
    std::filesystem::remove(path, ec);
    editor::EditorSettings untouched;
    assert(!editor::load_settings(path, untouched));
    assert(untouched.rounded_style);

    std::printf("test_editor_settings: all passed\n");
    return 0;
}
