// UI-52：架构规则的守卫测试。
//
// 设计文档（.design/ui-redesign.md §3 / §6）把「依赖方向」和几条量化指标写成了契约。
// 没有断言守着，它们会在下一次改动里悄悄失效——本测试就是那道闸门。
//
// 检查方式：直接读源文件做文本断言（不引入额外工具链，符合 AGENTS 第 9 条）。
// 源码根目录由 CMake 通过 COSINE_SOURCE_DIR 传入。
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "ui/node.hpp"
#include "ui/node.hpp"

namespace fs = std::filesystem;

namespace
{
int g_passed = 0;
int g_failed = 0;

void check(bool ok, const std::string& name, const std::string& detail = std::string())
{
    if (ok) {
        ++g_passed;
        std::printf("ok      %s\n", name.c_str());
        return;
    }
    ++g_failed;
    std::printf("FAIL    %s -- %s\n", name.c_str(), detail.c_str());
}

fs::path ui_root() { return fs::path(COSINE_SOURCE_DIR) / "src" / "ui"; }
fs::path src_root() { return fs::path(COSINE_SOURCE_DIR) / "src"; }

std::string read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

// 统计某个目录（递归）里所有头/源文件含指定片段的次数。
int count_occurrences(const fs::path& dir, const std::string& needle, const std::vector<std::string>& exts)
{
    int total = 0;
    if (!fs::exists(dir)) return total;
    for (const auto& entry : fs::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        bool wanted = false;
        for (const auto& e : exts) wanted = wanted || (ext == e);
        if (!wanted) continue;
        const std::string text = read_file(entry.path());
        std::size_t pos = 0;
        while ((pos = text.find(needle, pos)) != std::string::npos) {
            ++total;
            pos += needle.size();
        }
    }
    return total;
}

// 逐行扫描：跳过纯注释行（避免把文档/注释里的文字算成违规）。
// 去掉行尾注释（处理 `code;  // 说明 children_ …` 这种情况）。
std::string strip_line_comment(const std::string& line)
{
    const std::size_t pos = line.find("//");
    return pos == std::string::npos ? line : line.substr(0, pos);
}

// 词边界匹配：避免 remove_children_if 这类标识符被当成 children_ 访问。
bool has_token(const std::string& line, const std::string& token)
{
    std::size_t pos = 0;
    while ((pos = line.find(token, pos)) != std::string::npos) {
        const bool left_ok = pos == 0 || !(std::isalnum(static_cast<unsigned char>(line[pos - 1]))
                                           || line[pos - 1] == '_');
        const std::size_t end = pos + token.size();
        const bool right_ok = end >= line.size()
            || !(std::isalnum(static_cast<unsigned char>(line[end])) || line[end] == '_');
        if (left_ok && right_ok) return true;
        pos = end;
    }
    return false;
}

int count_code_lines_with(const fs::path& dir, const std::string& needle,
                          const std::vector<std::string>& exts)
{
    int total = 0;
    if (!fs::exists(dir)) return total;
    for (const auto& entry : fs::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        bool wanted = false;
        for (const auto& e : exts) wanted = wanted || (ext == e);
        if (!wanted) continue;
        std::istringstream in(read_file(entry.path()));
        std::string line;
        while (std::getline(in, line)) {
            const std::string code = strip_line_comment(line);
            if (!has_token(code, needle)) continue;
            ++total;
        }
    }
    return total;
}
} // namespace

// D1：纯几何/布局工具层不得依赖控件树。
// 注：`layout_utils.hpp` 不在此列——它的签名就是「对某个 Node 求内容区」（
// content_rect(const Node&) / place_positioned_children），属于「控件适配层」，
// 不是几何原语。真正该独立的原语是 rect / align / layout_metrics / layout_budget / measure_cache。
void test_geometry_does_not_depend_on_nodes()
{
    // UI-53 后纯原语住在 geom/（measure_cache 在 layout/）。
    // 注意：文件不存在时必须判失败——否则路径写错会让断言“真空通过”。
    const fs::path geom = ui_root() / "geom";
    for (const char* file : {"align.hpp", "rect.hpp", "layout_metrics.hpp", "layout_budget.hpp"}) {
        const fs::path p = geom / file;
        if (!fs::exists(p)) {
            check(false, std::string("D1: geom/") + file + " exists");
            continue;
        }
        const std::string text = read_file(p);
        check(!contains(text, "#include \"ui/node.hpp\""),
              std::string("D1: geom/") + file + " does not include the node tree");
    }
    const fs::path cache = ui_root() / "layout" / "measure_cache.hpp";
    check(fs::exists(cache), "D1: layout/measure_cache.hpp exists");
    if (fs::exists(cache)) {
        const std::string text = read_file(cache);
        check(!contains(text, "#include \"ui/node.hpp\""),
              "D1: layout/measure_cache.hpp does not include the node tree");
    }
}

// D3：样式层不得依赖具体控件。
void test_style_does_not_depend_on_widgets()
{
    // UI-53 后样式层住在 ui/style/；逐个文件检查不得 include 具体控件。
    const fs::path style = ui_root() / "style";
    if (!fs::exists(style)) {
        check(false, "D3: ui/style/ exists");
        return;
    }
    for (const auto& entry : fs::directory_iterator(style)) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".hpp" && ext != ".cpp") continue;
        const std::string text = read_file(entry.path());
        const bool bad = contains(text, "#include \"ui/widgets/primitives/")
            || contains(text, "#include \"ui/widgets/containers/")
            || contains(text, "#include \"ui/widgets/composites/")
            || contains(text, "#include \"ui/widgets/views/");
        check(!bad, "D3: style/" + entry.path().filename().string()
                        + " does not include concrete widgets");
    }
}

// D10：不得有进程级可变回退（主题 / 图集指针）。
// 曾经的 `active_font_atlas()` 与 `ui::Environment` 都是可写全局，谁在什么时候设的不可推理；
// 现在主题与图集只经 UIContext 注入，无 context 时回退到只读默认主题。
void test_graphics_has_no_mutable_globals()
{
    const std::vector<std::string> exts{".hpp", ".cpp"};
    const int hits = count_occurrences(src_root() / "graphics", "active_font_atlas", exts);
    check(hits == 0, "D10: graphics/ has no active_font_atlas global",
          "hits=" + std::to_string(hits));

    const int env = count_occurrences(ui_root(), "environment()", exts);
    check(env == 0, "D10: no environment() global fallback",
          "hits=" + std::to_string(env));
    check(!fs::exists(ui_root() / "system" / "environment.hpp"),
          "D10: system/environment.hpp is gone");
}

// D9：绘制入口唯一——`append_to` 只在 Node 覆写（final），控件只实现 paint(PaintContext&)。
// 否则每个控件都能绕过上下文，重新去查全局主题 / 全局字体图集。
void test_paint_entry_is_unique()
{
    const std::vector<std::string> exts{".hpp", ".cpp"};
    int outside = 0;
    for (const auto& entry : fs::recursive_directory_iterator(ui_root())) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".hpp" && ext != ".cpp") continue;
        if (entry.path().filename() == "node.hpp") continue;
        std::istringstream in(read_file(entry.path()));
        std::string line;
        while (std::getline(in, line)) {
            const std::string code = strip_line_comment(line);
            if (code.find("append_to(") == std::string::npos) continue;
            // 允许调用 append_to（画图元 / 递归子项），只禁「重写它」。
            if (code.find(" const override") != std::string::npos ||
                code.find(" const final") != std::string::npos) {
                ++outside;
            }
        }
    }
    check(outside == 0, "D9: append_to is final on Node; widgets override paint() only",
          "hits=" + std::to_string(outside));
}

// D8：style/ 是纯样式（主题 + 角色解析），不碰绘制；绘制只能住在 paint/。
// 反向依赖（style → graphics/DrawList）会让“解析样式”与“写入顶点”又混在一起。
void test_style_does_not_draw()
{
    const fs::path style = ui_root() / "style";
    if (!fs::exists(style)) return;
    int hits = 0;
    for (const auto& entry : fs::recursive_directory_iterator(style)) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".hpp" && ext != ".cpp") continue;
        const std::string text = read_file(entry.path());
        if (contains(text, "#include \"graphics/") ||
            contains(text, "#include \"ui/paint/")) {
            ++hits;
        }
    }
    check(hits == 0, "D8: ui/style does not include graphics/* or ui/paint/*",
          "hits=" + std::to_string(hits));
}

// D6：UI 层不得依赖平台后端。
// 视图尺寸与光标由 app 通过 UISystem::set_viewport / UiHost 注入，
// 否则会出现「ui 高层直接吃 backend 低层」的反向依赖。
void test_ui_does_not_depend_on_backend()
{
    const std::vector<std::string> exts{".hpp", ".cpp"};
    const int hits = count_occurrences(ui_root(), "#include \"backend/", exts)
        + count_occurrences(ui_root(), "#include \"platform/", exts);
    check(hits == 0, "D6: src/ui does not include backend/* or platform/*",
          "hits=" + std::to_string(hits));

    // ui/system 也不得认识具体控件（调度器只认识 Node）。
    const int concrete = count_occurrences(ui_root() / "system", "#include \"ui/widgets/composites/", exts)
        + count_occurrences(ui_root() / "system", "#include \"ui/widgets/views/", exts)
        + count_occurrences(ui_root() / "system", "#include \"ui/widgets/containers/", exts);
    check(concrete == 0, "D6: ui/system does not include concrete widgets",
          "hits=" + std::to_string(concrete));

    // 反向：backend/platform 也不得 include ui/（图集与主题只经接口/上下文注入）。
    const int reverse = count_occurrences(src_root() / "backend", "#include \"ui/", exts)
        + count_occurrences(src_root() / "backend", "../../ui/", exts)
        + count_occurrences(src_root() / "platform", "#include \"ui/", exts);
    check(reverse == 0, "D6: backend/platform do not include ui/*",
          "hits=" + std::to_string(reverse));
}

// D7：平台细节只活在 backend/ 与 platform/（窗口实现与 GLFW 挨在一起）。
// 应用层（src/*.cpp）与 ui 层都不得直接调 GLFW：窗口、事件、光标均由
// backend::Window 实现（events::EventSource + 自有回调桥）。
void test_glfw_is_confined_to_backend()
{
    int outside = 0;
    std::string first_hit;
    for (const auto& entry : fs::recursive_directory_iterator(src_root())) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".hpp" && ext != ".cpp") continue;
        const fs::path relative = fs::relative(entry.path(), src_root());
        const std::string path = relative.string();
        if (path.rfind("backend", 0) == 0 || path.rfind("platform", 0) == 0) continue;
        const std::string text = read_file(entry.path());
        if (!contains(text, "glfw")) continue;
        if (outside == 0) first_hit = path;
        ++outside;
    }
    check(outside == 0, "D7: GLFW stays inside src/backend or src/platform",
          "hits=" + std::to_string(outside) + " first=" + first_hit);
}

// D5（UI-54/R8）：旧路径已彻底清除——ui 根只留 Node 模块（node.hpp/node.cpp）与
// 语义投影（semantics.hpp），没有 element/ 目录，也没有转发头。
void test_shims_are_gone()
{
    std::vector<std::string> root_files;
    int shims = 0;
    for (const auto& entry : fs::directory_iterator(ui_root())) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext == ".hpp" || ext == ".cpp") {
            root_files.push_back(entry.path().filename().string());
        }
        if (ext != ".hpp") continue;
        if (contains(read_file(entry.path()), "兼容转发")) ++shims;
    }
    std::sort(root_files.begin(), root_files.end());
    const std::vector<std::string> expected{"node.cpp", "node.hpp", "semantics.hpp"};
    check(root_files == expected, "D5: ui root holds only node.* and semantics.hpp",
          "found=" + std::to_string(root_files.size()));
    check(!fs::exists(ui_root() / "element") && !fs::exists(ui_root() / "widget.hpp"),
          "D5: element/ and widget.hpp are gone");
    check(shims == 0, "D5: no forwarding shims left", "found=" + std::to_string(shims));
}

// D2：基础控件与容器不得反向依赖复合控件/视图。
void test_lower_layers_do_not_include_upper_layers()
{
    const std::vector<std::string> exts{".hpp", ".cpp"};
    const int core_up = count_occurrences(ui_root() / "widgets" / "primitives", "#include \"ui/widgets/composites/", exts)
        + count_occurrences(ui_root() / "widgets" / "primitives", "#include \"ui/widgets/views/", exts);
    check(core_up == 0, "D2: ui/core does not include composites/views",
          "hits=" + std::to_string(core_up));

    const int containers_up = count_occurrences(ui_root() / "widgets" / "containers", "#include \"ui/widgets/composites/", exts)
        + count_occurrences(ui_root() / "widgets" / "containers", "#include \"ui/widgets/views/", exts);
    check(containers_up == 0, "D2: ui/containers does not include composites/views",
          "hits=" + std::to_string(containers_up));
}

// K2：树存储私有——只有 Node 的实现（ui/node.hpp + ui/node.cpp）能碰 children_。
void test_tree_storage_is_private()
{
    int outside = 0;
    int inside = 0;
    for (const auto& entry : fs::recursive_directory_iterator(ui_root())) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension().string();
        if (ext != ".hpp" && ext != ".cpp") continue;
        const std::string name = entry.path().filename().string();
        const bool is_node_module = entry.path().parent_path() == ui_root()
            && (name == "node.hpp" || name == "node.cpp");
        std::istringstream in(read_file(entry.path()));
        std::string line;
        while (std::getline(in, line)) {
            if (!has_token(strip_line_comment(line), "children_")) continue;
            if (is_node_module) ++inside;
            else ++outside;
        }
    }
    check(inside > 0, "K2: ui/node.{hpp,cpp} owns the child storage");
    check(outside == 0, "K2: no children_ access outside the node module",
          "hits=" + std::to_string(outside));
}

// K3：几何只能经 set_geometry 写（写点全部在 ui/node.hpp 的入口函数里）。
void test_geometry_single_write_entry()
{
    int outside = 0;
    for (const char* needle : {"bounds_ =", "bounds_.pos =", "bounds_.size ="}) {
        for (const auto& entry : fs::recursive_directory_iterator(ui_root())) {
            if (!entry.is_regular_file()) continue;
            const auto ext = entry.path().extension().string();
            if (ext != ".hpp" && ext != ".cpp") continue;
            if (entry.path().filename() == "node.hpp") continue;
            std::istringstream in(read_file(entry.path()));
            std::string line;
            while (std::getline(in, line)) {
                const std::string code = strip_line_comment(line);
                if (code.find(needle) != std::string::npos) ++outside;
            }
        }
    }
    check(outside == 0, "K3: geometry writes only inside set_geometry family",
          "outside_hits=" + std::to_string(outside));
}

// K5：基类虚函数数量上限（布局机制已合并进 Node）。
// on_event 是唯一的事件入口，17 个钩子是它的默认实现（保留以兼容 33 个控件）。
void test_base_virtual_budget()
{
    int virtuals = 0;
    int on_hooks = 0;
    bool has_entry = false;
    for (const char* file : {"node.hpp"}) {
        std::istringstream in(read_file(ui_root() / file));
        std::string line;
        while (std::getline(in, line)) {
            const std::size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos) continue;
            if (line.compare(first, 8, "virtual ") != 0) continue;
            ++virtuals;
            if (line.find(" on_") != std::string::npos) ++on_hooks;
            if (line.find("on_event(") != std::string::npos) has_entry = true;
        }
    }
    check(virtuals <= 46, "K5: Node virtual budget (<= 46)",
          "virtuals=" + std::to_string(virtuals));
    check(has_entry, "K5: on_event is the single event entry point");
    check(on_hooks == 18, "K5: the 17 hooks + on_event live in Node",
          "hooks=" + std::to_string(on_hooks));
}

// K1/K6：状态与缓存各只有一处。
void test_state_and_cache_ownership()
{
    const std::vector<std::string> exts{".hpp", ".cpp"};
    check(count_code_lines_with(ui_root(), "bool enabled_", exts) == 0,
          "K1: no per-widget enabled_ field");
    check(count_code_lines_with(ui_root(), "bool pressed_", exts) == 0,
          "K1: no per-widget pressed_ field");
    check(count_code_lines_with(ui_root(), "bool dragging_", exts) == 0,
          "K1: no per-widget dragging_ field");
    check(count_code_lines_with(ui_root(), "control_state(", exts) == 0,
          "K1: control_state() free function is gone (use Interaction::state)");
    check(count_code_lines_with(ui_root(), "struct MeasureKey", exts) == 1,
          "K6: exactly one MeasureKey definition (measure_cache.hpp)");
}

// K7（UI-37/UI-56）：布局意图的写入点收敛——`layout_.` 的直接赋值只能出现在
// LayoutBox（layout/layout_box.hpp）里：set_layout_spec 批量 10 处 + set_absolute_pos 1 处。
// node.hpp/node.cpp 只转发，不再直接写字段。
void test_layout_single_writer()
{
    const auto count_in = [&](const fs::path& rel) {
        int writes = 0;
        const std::string text = read_file(ui_root() / rel);
        for (const char* field : {"align_self", "has_align", "flex_grow", "size_percent",
                                  "aspect_ratio", "fill_x", "fill_y", "min_size", "max_size",
                                  "preferred", "absolute_pos"}) {
            const std::string needle = std::string("layout_.") + field + " =";
            std::size_t pos = 0;
            while ((pos = text.find(needle, pos)) != std::string::npos) {
                const std::size_t after = pos + needle.size();
                if (after < text.size() && text[after] != '=') ++writes;
                pos = after;
            }
        }
        return writes;
    };

    check(count_in("layout/layout_box.hpp") == 11,
          "K7: layout_ is written only in LayoutBox (set_layout_spec + absolute_pos)");
    check(count_in("node.hpp") + count_in("node.cpp") == 0,
          "K7: Node only forwards to LayoutBox, never writes layout_ directly");
}

// K8：单类结构——`Node` 是唯一元素类型；布局机制不再有第二个类。
// 「容纳子节点」直接在 Node 上抽象（add → adopt），LeafNode / ContainerNode 已删除。
void test_node_single_class()
{
    // 树元素、布局节点、控件都是同一个类，不存在需要下行的分层，也没有别名。
    check(sizeof(decltype(std::declval<const xel::ui::Node&>().children()))
              == sizeof(std::vector<std::unique_ptr<xel::ui::Node>>),
          "children() stores Node");
    check(fs::exists(ui_root() / "node.hpp")
              && !fs::exists(ui_root() / "node" / "layout_node.hpp"),
          "K8: node.hpp is the only node header (layout_node.hpp is gone)");
    check(!fs::exists(ui_root() / "element"),
          "K8: element/ is gone (node lives at ui/node.hpp)");

    // 中间基类不许复活：头文件不存在，源码里也没有引用。
    check(!fs::exists(ui_root() / "node" / "leaf_node.hpp")
              && !fs::exists(ui_root() / "node" / "container_node.hpp"),
          "K8: leaf_node.hpp / container_node.hpp are gone");
    const std::vector<std::string> exts{".hpp", ".cpp"};
    const int legacy = count_occurrences(ui_root(), "LeafNode", exts)
        + count_occurrences(ui_root(), "ContainerNode", exts);
    check(legacy == 0, "K8: no LeafNode / ContainerNode references in src/ui",
          "hits=" + std::to_string(legacy));
    const int classes = count_occurrences(ui_root(), "class LayoutNode", exts);
    check(classes == 0, "K8: LayoutNode class no longer exists",
          "hits=" + std::to_string(classes));

    // 容纳子节点的能力在 Node：add() 默认转发到 adopt()。
    const std::string node_text = read_file(ui_root() / "node.hpp");
    check(contains(node_text, "void add(std::unique_ptr<Node> child) { adopt(std::move(child)); }"),
          "K8: Node::add defaults to adopt() (containment lives on Node)");
}

int main()
{
    test_geometry_does_not_depend_on_nodes();
    test_style_does_not_depend_on_widgets();
    test_style_does_not_draw();
    test_paint_entry_is_unique();
    test_graphics_has_no_mutable_globals();
    test_ui_does_not_depend_on_backend();
    test_glfw_is_confined_to_backend();
    test_shims_are_gone();
    test_lower_layers_do_not_include_upper_layers();
    test_tree_storage_is_private();
    test_geometry_single_write_entry();
    test_base_virtual_budget();
    test_state_and_cache_ownership();
    test_layout_single_writer();
    test_node_single_class();

    std::printf("architecture: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
