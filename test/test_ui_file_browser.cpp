#include "ui/widgets/views/file_browser.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/color_rect.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

namespace fs = std::filesystem;

namespace
{
using xel::ui::FileBrowser;

bool nearly(float a, float b)
{
    return std::fabs(a - b) < 1e-3f;
}

// 造一棵固定目录树：sub_a/ sub_b/ alpha.cos zeta.cos notes.txt
fs::path make_fixture()
{
    const fs::path dir = fs::temp_directory_path() / "cosine_file_browser_fixture";
    fs::remove_all(dir);
    fs::create_directories(dir / "sub_b");
    fs::create_directories(dir / "sub_a");
    std::ofstream(dir / "zeta.cos") << "z";
    std::ofstream(dir / "alpha.cos") << "a";
    std::ofstream(dir / "notes.txt") << "n";
    return dir;
}

// 目录在前、各自按名字升序；扩展名过滤只作用于文件
void test_ordering_and_filter()
{
    const fs::path dir = make_fixture();
    FileBrowser browser;
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());

    assert(browser.entry_count() == 5);
    assert(browser.entry_name(0) == ".." && browser.entry_is_directory(0));
    assert(browser.entry_name(1) == "sub_a" && browser.entry_is_directory(1));
    assert(browser.entry_name(2) == "sub_b" && browser.entry_is_directory(2));
    assert(browser.entry_name(3) == "alpha.cos" && !browser.entry_is_directory(3));
    assert(browser.entry_name(4) == "zeta.cos" && !browser.entry_is_directory(4));

    // 扩展名过滤大小写不敏感
    browser.set_extension_filter(".COS");
    assert(browser.entry_count() == 5);

    // 去掉过滤后 .txt 也可见
    browser.set_extension_filter("");
    assert(browser.entry_count() == 6);

    fs::remove_all(dir);
}

// 单击选中并回调；双击文件触发 activate 双击目录只换目录
void test_click_and_activate()
{
    const fs::path dir = make_fixture();
    FileBrowser browser(glm::vec2{400.0f, 300.0f});
    browser.set_row_height(30.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});

    int selects = 0;
    int activates = 0;
    browser.set_on_select([&selects] { ++selects; });
    browser.set_on_activate([&activates] { ++activates; });

    // 第 3 行（0 基）是 alpha.cos
    const float file_y = 3.0f * 30.0f + 15.0f;
    assert(browser.on_mouse_down({20.0f, file_y}, 0));
    assert(selects == 1);
    assert(browser.selected_name() == "alpha.cos");
    assert(!browser.selected_is_directory());
    assert(browser.selected_path() == (dir / "alpha.cos").string());

    assert(browser.on_double_click({20.0f, file_y}, 0));
    assert(activates == 1);

    // 双击目录 sub_a：进入 目录变化回调
    int directory_changes = 0;
    browser.set_on_directory_changed([&directory_changes] { ++directory_changes; });
    const float dir_y = 1.0f * 30.0f + 15.0f;
    assert(browser.on_double_click({20.0f, dir_y}, 0));
    assert(activates == 1);
    assert(directory_changes == 1);
    assert(browser.directory() == (dir / "sub_a").string());

    // 在空目录里双击 ".." 回到上级
    assert(browser.entry_name(0) == "..");
    assert(browser.on_double_click({20.0f, 15.0f}, 0));
    assert(browser.directory() == dir.string());

    fs::remove_all(dir);
}

// 好路径拼接：相对名基于当前目录 绝对名原样返回
void test_resolve()
{
    const fs::path dir = make_fixture();
    FileBrowser browser;
    browser.set_directory(dir.string());

    assert(browser.resolve("a.cos") == (dir / "a.cos").string());
    const fs::path absolute = fs::temp_directory_path() / "cosine_abs_probe.cos";
    assert(browser.resolve(absolute.string()) == absolute.string());
    assert(browser.resolve("").empty());

    fs::remove_all(dir);
}

// 行高不足时内容可滚动 且滚出边界被夹回
void test_scroll_clamped()
{
    const fs::path dir = make_fixture();
    FileBrowser browser(glm::vec2{400.0f, 60.0f});
    browser.set_row_height(30.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 60.0f}});
    assert(browser.entry_count() == 5);

    // 已在顶上再往上滚：不消费 让外层容器接手（与 ScrollView / ListView 一致）
    assert(!browser.on_scroll({10.0f, 10.0f}, {0.0f, 5.0f}));
    assert(browser.on_scroll({10.0f, 10.0f}, {0.0f, -500.0f})); // 滚到顶
    // 还在底再往下滚：目标不再变化 不消费
    assert(!browser.on_scroll({10.0f, 10.0f}, {0.0f, -500.0f}));
    // 往回滚：目标变回 0
    assert(browser.on_scroll({10.0f, 10.0f}, {0.0f, 500.0f}));
    assert(!browser.on_scroll({10.0f, 10.0f}, {0.0f, 500.0f}));

    // 高度足够时不吞滚轮
    FileBrowser tall(glm::vec2{400.0f, 400.0f});
    tall.set_directory(dir.string());
    tall.arrange({{0.0f, 0.0f}, {400.0f, 400.0f}});
    assert(!tall.on_scroll({10.0f, 10.0f}, {0.0f, 3.0f}));

    fs::remove_all(dir);
}
// 滚动手感与内部 Table 一致：平滑模式下滚轮只改目标 推进后位置才开始变
// （历史缺陷：FileBrowser 曾自己 on_scroll 直接 jump_to 绕过平滑 同一个 Table 换宿主就换手感）
void test_scroll_matches_table()
{
    const fs::path dir = make_fixture();
    FileBrowser browser(glm::vec2{400.0f, 90.0f});
    browser.set_row_height(30.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 90.0f}});

    // Smooth：滚轮只改目标 不立即到位
    assert(browser.on_scroll({10.0f, 10.0f}, {0.0f, -1.0f}));
    assert(nearly(browser.scroll_offset(), 0.0f));

    // 平滑推进由 FileBrowser 转给 Table 的 update
    browser.update(0.016f);
    assert(browser.scroll_offset() > 0.0f);

    // Line：立即到位
    browser.set_scroll_mode(xel::ui::ScrollMode::Line);
    browser.set_scroll_value(0.0f);
    assert(browser.on_scroll({10.0f, 10.0f}, {0.0f, -1.0f}));
    assert(browser.scroll_offset() > 0.0f);

    fs::remove_all(dir);
}

// 弹性宽度：默认固定；auto_width 时按父宽 并受 min/max 夹取
void test_auto_width()
{
    FileBrowser fixed(glm::vec2{400.0f, 300.0f});
    assert(fixed.fixed_size());
    assert(nearly(fixed.measure({700.0f, 900.0f}).x, 400.0f));

    FileBrowser flex(glm::vec2{400.0f, 300.0f});
    flex.set_auto_width(true);
    flex.set_min_size({200.0f, 300.0f});
    flex.set_max_size({2000.0f, 300.0f});
    assert(!flex.fixed_size());
    // 自然宽度 = min_size.x 由父容器 flex_grow 扩展
    const glm::vec2 m = flex.measure({700.0f, 900.0f});
    assert(nearly(m.x, 200.0f) && nearly(m.y, 300.0f));

    // 在 Hbox 中：100 固定 + 8 间距 + 弹性列表占剩余 292
    xel::ui::Hbox row{0.0f, 0.0f, 400.0f, 300.0f};
    row.set_padding(0.0f);
    row.set_spacing(8.0f);
    row.add(std::make_unique<xel::ui::ColorRect>(0.0f, 0.0f, 100.0f, 300.0f,
                                                glm::vec4{1.0f}));
    auto flex_ptr = std::make_unique<FileBrowser>(glm::vec2{400.0f, 300.0f});
    flex_ptr->set_auto_width(true);
    flex_ptr->set_min_size({200.0f, 300.0f});
    flex_ptr->set_max_size({2000.0f, 300.0f});
    flex_ptr->set_flex_grow(1.0f);
    row.add(std::move(flex_ptr));
    row.measure({400.0f, 300.0f});
    row.arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});
    assert(nearly(row.children().back()->width(), 292.0f));
}

// 开表头后：表头区域不命中 行号从表头下方开始
void test_header_hit_offset()
{
    const fs::path dir = make_fixture();
    FileBrowser browser(glm::vec2{400.0f, 300.0f});
    browser.set_row_height(30.0f);
    browser.set_header_height(28.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});
    assert(browser.entry_count() == 5);

    assert(!browser.on_mouse_down({20.0f, 10.0f}, 0));
    assert(browser.on_mouse_down({20.0f, 28.0f + 15.0f}, 0));
    assert(browser.selected_index() == 0);
    assert(browser.on_mouse_down({20.0f, 28.0f + 30.0f + 15.0f}, 0));
    assert(browser.selected_index() == 1);

    fs::remove_all(dir);
}

// 名字过滤：大小写不敏感、与扩展名叠加、".." 保留
void test_name_filter()
{
    const fs::path dir = make_fixture();
    FileBrowser browser;
    browser.set_directory(dir.string());
    assert(browser.entry_count() == 6);

    browser.set_name_filter("COS");
    assert(browser.entry_count() == 3);
    assert(browser.entry_name(0) == "..");
    assert(browser.entry_name(1) == "alpha.cos");
    assert(browser.entry_name(2) == "zeta.cos");

    browser.set_name_filter("sub");
    assert(browser.entry_count() == 3);
    assert(browser.entry_name(1) == "sub_a");
    assert(browser.entry_name(2) == "sub_b");

    browser.set_extension_filter(".cos");
    browser.set_name_filter("alpha");
    assert(browser.entry_count() == 2);
    assert(browser.entry_name(1) == "alpha.cos");

    fs::remove_all(dir);
}

// 键盘：Home / End / PageUp / PageDown
void test_keyboard_navigation()
{
    const fs::path dir = make_fixture();
    using xel::event::KeyCode;
    using xel::event::Modifier;

    FileBrowser browser(glm::vec2{400.0f, 300.0f});
    browser.set_row_height(30.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});
    assert(browser.entry_count() == 5);

    browser.on_key_down(KeyCode::Home, Modifier::None);
    assert(browser.selected_index() == 0);
    browser.on_key_down(KeyCode::End, Modifier::None);
    assert(browser.selected_index() == 4);
    browser.on_key_down(KeyCode::PageUp, Modifier::None);
    assert(browser.selected_index() == 0);
    browser.on_key_down(KeyCode::PageDown, Modifier::None);
    assert(browser.selected_index() == 4);

    // 小视口：60 / 30 = 2 行一页
    FileBrowser small(glm::vec2{400.0f, 60.0f});
    small.set_row_height(30.0f);
    small.set_extension_filter(".cos");
    small.set_directory(dir.string());
    small.arrange({{0.0f, 0.0f}, {400.0f, 60.0f}});
    small.on_key_down(KeyCode::Home, Modifier::None);
    small.on_key_down(KeyCode::PageDown, Modifier::None);
    assert(small.selected_index() == 2);
    small.on_key_down(KeyCode::PageDown, Modifier::None);
    assert(small.selected_index() == 4);

    fs::remove_all(dir);
}

// 过滤/刷新保留同名选中；切目录清空
void test_selection_preserved_on_filter()
{
    const fs::path dir = make_fixture();
    FileBrowser browser;
    browser.set_directory(dir.string());
    browser.select_index(3);
    assert(browser.selected_name() == "alpha.cos");

    browser.set_extension_filter(".cos");
    assert(browser.selected_name() == "alpha.cos");
    browser.set_name_filter("alpha");
    assert(browser.selected_name() == "alpha.cos");

    browser.set_name_filter("zeta");
    assert(browser.selected_name().empty());

    browser.set_name_filter("");
    browser.select_index(1);
    browser.set_directory(dir.string());
    assert(browser.selected_index() == -1);

    fs::remove_all(dir);
}

// 浏览器清空选择时 内部 Table 的选中行必须一起清掉
void test_selection_cleared_with_directory()
{
    const fs::path dir = make_fixture();
    FileBrowser browser(glm::vec2{400.0f, 300.0f});
    browser.set_row_height(30.0f);
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    browser.arrange({{0.0f, 0.0f}, {400.0f, 300.0f}});

    auto* table = dynamic_cast<xel::ui::Table*>(browser.children().front().get());
    assert(table != nullptr);

    assert(browser.on_mouse_down({20.0f, 3.0f * 30.0f + 15.0f}, 0));
    assert(browser.selected_index() == 3);
    assert(table->selected() == 3);

    // 切到空目录 浏览器无选中 Table 也必须无选中
    browser.set_directory((dir / "sub_a").string());
    assert(browser.selected_index() == -1);
    assert(table->selected() == -1);

    fs::remove_all(dir);
}

// 隐藏文件开关 目录错误状态 以及 set_directory 的回调语义
void test_hidden_error_and_directory_callback()
{
    const fs::path dir = make_fixture();
    std::ofstream(dir / ".hidden.cos") << "h";

    FileBrowser browser;
    browser.set_extension_filter(".cos");
    browser.set_directory(dir.string());
    assert(browser.entry_count() == 5);

    browser.set_show_hidden(true);
    assert(browser.entry_count() == 6);
    assert(browser.entry_name(3) == ".hidden.cos");

    int changes = 0;
    browser.set_on_directory_changed([&changes] { ++changes; });
    browser.set_directory((dir / "sub_a").string());
    assert(changes == 1);

    browser.set_directory((dir / "missing").string());
    assert(!browser.error().empty());

    fs::remove_all(dir);
}
} // namespace

int main()
{
    test_ordering_and_filter();
    test_click_and_activate();
    test_resolve();
    test_scroll_clamped();
    test_auto_width();
    test_header_hit_offset();
    test_name_filter();
    test_keyboard_navigation();
    test_selection_preserved_on_filter();
    test_selection_cleared_with_directory();
    test_hidden_error_and_directory_callback();
    std::printf("test_ui_file_browser: all passed\n");
    return 0;
}
