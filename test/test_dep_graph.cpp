#include "analysis.hpp"
#include "clang_backend.hpp"
#include "graph_view.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;
int g_failed = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failed;
}

void write_file(const fs::path& path, const std::string& text)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary);
    out << text;
}

bool has_exclude(const std::vector<std::string>& list, const std::string& item)
{
    for (const std::string& value : list) {
        if (value == item) return true;
    }
    return false;
}
} // namespace

int main()
{
    using namespace dep_graph;

    const std::vector<std::string> defaults = default_excludes();
    check(has_exclude(defaults, "build*"), "default exclude build*");
    check(has_exclude(defaults, "_deps"), "default exclude _deps");
    check(has_exclude(defaults, "third_party"), "default exclude third_party");
    check(has_exclude(defaults, "assets"), "default exclude assets");
    check(has_exclude(defaults, "docs"), "default exclude docs");
    check(has_exclude(defaults, "scripts"), "default exclude scripts");
    check(has_exclude(defaults, "interpreter"), "default exclude interpreter");
    check(has_exclude(defaults, "tools"), "default exclude tools");
    check(has_exclude(defaults, "examples"), "default exclude examples");
    check(matches_exclude("build/debug/foo.hpp", defaults), "exclude nested build");
    check(matches_exclude("build-release/foo.hpp", defaults), "exclude build-release");
    check(matches_exclude("cmake-build-debug/foo.hpp", defaults), "exclude cmake-build-*");
    check(matches_exclude("external/third/foo.hpp", defaults), "exclude external dir");
    check(matches_exclude("assets/foo.hpp", defaults), "exclude assets dir");
    check(matches_exclude("docs/foo.hpp", defaults), "exclude docs dir");
    check(matches_exclude("scripts/foo.hpp", defaults), "exclude scripts dir");
    check(matches_exclude("interpreter/lexer.h", defaults), "exclude interpreter dir");
    check(matches_exclude("tools/export_bench/main.cpp", defaults), "exclude tools dir");
    check(matches_exclude("examples/dep_graph/main.cpp", defaults), "exclude examples dir");
    check(!matches_exclude("src/ui/node.hpp", defaults), "keep src");
    check(!matches_exclude("test/test_dep_graph.cpp", defaults), "keep test");
    check(glob_match("build*", "build-ci"), "glob *");
    check(glob_match("foo?bar", "fooXbar"), "glob ?");
    check(!glob_match("foo?bar", "fooXXbar"), "glob ? one char");
    check(matches_exclude("src/generated/foo.hpp", {"src/generated"}), "path prefix exclude");
    check(matches_exclude("src/generated/sub/foo.hpp", {"src/generated/**"}), "path ** exclude");
    check(matches_exclude("examples/foo/bar.cpp", {"examples/*/*.cpp"}), "path glob exclude");
    check(!matches_exclude("examples/dep_graph/main.cpp", {"examples", "!examples/dep_graph"}),
          "negated exclude re-includes path");
    check(!matches_exclude("src/backend/a.cpp", {"src", "!src/backend"}),
          "!src/backend re-includes backend");
    check(matches_exclude("examples/dep_graph/main.cpp", {"!examples/dep_graph", "examples"}),
          "last matching pattern wins");

    fs::path root = fs::temp_directory_path() / "cosine_dep_graph_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    write_file(root / "src/a.hpp",
               "#pragma once\n"
               "#include \"b.hpp\"\n"
               "#include \"c.hpp\"\n"
               "#include \"missing_local.hpp\"\n"
               "#include <vector>\n");
    write_file(root / "src/b.hpp",
               "#pragma once\n"
               "#include \"c.hpp\"\n"
               "#include \"a.hpp\"\n");
    write_file(root / "src/c.hpp", "#pragma once\n#include <vector>\n");
    write_file(root / "src/main.cpp",
               "#include \"a.hpp\"\n"
               "#if defined(_WIN32)\n"
               "#include \"b.hpp\"\n"
               "#endif\n");
    write_file(root / "examples/foo/sample.hpp", "#pragma once\n#include \"c.hpp\"\n");
    write_file(root / "interpreter/foo.h", "#pragma once\n");
    write_file(root / "tools/foo.cpp", "#include \"a.hpp\"\n");
    write_file(root / "build/generated.hpp", "#pragma once\n#include \"a.hpp\"\n");
    write_file(root / "assets/asset.hpp", "#pragma once\n");
    write_file(root / "docs/doc.hpp", "#pragma once\n");
    write_file(root / "scripts/tool.hpp", "#pragma once\n");

    AnalysisOptions options;
    options.root = root;
    options.build_dir = root / "build";
    options.excludes = defaults;
    AnalysisResult result = analyze(options);
    check(result.ok, "fixture analyze ok");
    check(result.stats.files == 4, "fixture file count");
    check(result.stats.headers == 3, "fixture header count");
    check(result.stats.sources == 1, "fixture source count");
    check(result.stats.project_edges == 6, "fixture project edges");
    check(result.stats.external_edges == 2, "fixture external edges");
    check(result.stats.unresolved == 1, "fixture unresolved edges");
    check(result.stats.conditional == 1, "fixture conditional edges");
    check(result.stats.cycles == 1, "fixture cycle count");
    check(result.stats.structural_candidates == 4, "fixture structural candidates");
    check(result.stats.orphan_headers == 0, "fixture orphan headers");
    check(result.edges.size() == 9, "fixture total edges");
    bool default_samples_excluded = true;
    for (const FileNode& node : result.nodes) {
        if (node.rel_path.rfind("examples/", 0) == 0 || node.rel_path.rfind("tools/", 0) == 0
            || node.rel_path.rfind("interpreter/", 0) == 0) {
            default_samples_excluded = false;
        }
    }
    check(default_samples_excluded, "default excludes examples/tools/interpreter");

    bool found_a_c = false;
    bool found_a_missing = false;
    bool found_main_b_cond = false;
    for (const IncludeEdge& edge : result.edges) {
        if (edge.from < 0 || edge.from >= static_cast<int>(result.nodes.size())) continue;
        const std::string& from = result.nodes[static_cast<std::size_t>(edge.from)].rel_path;
        if (from == "src/a.hpp" && edge.raw == "c.hpp") {
            found_a_c = true;
            check(edge.status == EdgeStatus::Project, "a -> c project");
            check(edge.structural_candidate, "a -> c structural candidate");
        }
        if (from == "src/a.hpp" && edge.raw == "missing_local.hpp") {
            found_a_missing = true;
            check(edge.status == EdgeStatus::Unresolved, "missing local unresolved");
        }
        if (from == "src/main.cpp" && edge.raw == "b.hpp") {
            found_main_b_cond = true;
            check(edge.conditional, "main -> b conditional");
        }
    }
    check(found_a_c, "a -> c edge found");
    check(found_a_missing, "a missing edge found");
    check(found_main_b_cond, "main -> b edge found");

    std::vector<SemanticUnusedHit> hits;
    hits.push_back({"src/a.hpp", 3, "c.hpp", "clang-tidy"});
    apply_semantic_hits(result, hits);
    check(result.unused_hits.size() == 1, "semantic hit recorded");
    check(result.stats.unused_hits == 1, "semantic hit stat");
    bool a_c_unused = false;
    for (const IncludeEdge& edge : result.edges) {
        if (edge.from < 0 || edge.from >= static_cast<int>(result.nodes.size())) continue;
        if (result.nodes[static_cast<std::size_t>(edge.from)].rel_path == "src/a.hpp"
            && edge.raw == "c.hpp") {
            a_c_unused = edge.semantic_unused;
        }
    }
    check(a_c_unused, "semantic hit marks edge");

    // 自定义排除：移除 assets 后重新扫描应包含 assets；排除 examples 路径后应去掉示例
    AnalysisOptions custom = options;
    custom.excludes.clear();
    for (const std::string& pattern : defaults) {
        if (pattern != "assets") custom.excludes.push_back(pattern);
    }
    custom.excludes.push_back("examples/foo");
    const AnalysisResult custom_result = analyze(custom);
    check(custom_result.stats.files == 5, "custom exclude count");
    bool has_asset = false;
    bool has_sample = false;
    for (const FileNode& node : custom_result.nodes) {
        if (node.rel_path == "assets/asset.hpp") has_asset = true;
        if (node.rel_path == "examples/foo/sample.hpp") has_sample = true;
    }
    check(has_asset, "removing assets exclusion includes asset header");
    check(!has_sample, "custom exclude removes example header");

    AnalysisOptions reinclude = options;
    reinclude.excludes = defaults;
    reinclude.excludes.push_back("!examples/foo");
    const AnalysisResult reinclude_result = analyze(reinclude);
    bool has_reincluded_sample = false;
    for (const FileNode& node : reinclude_result.nodes) {
        if (node.rel_path == "examples/foo/sample.hpp") has_reincluded_sample = true;
    }
    check(has_reincluded_sample, "!pattern adds path back while parent excluded");
    check(reinclude_result.stats.files == 5, "reincluded fixture file count");

    // clang-tidy 输出解析
    const std::string line =
        root.generic_string() + "/src/a.hpp:3:1: warning: included header c.hpp is not used directly [misc-include-cleaner]\n";
    std::vector<SemanticUnusedHit> parsed_hits;
    std::vector<std::string> warnings;
    parse_clang_tidy_output(line, root, parsed_hits, warnings);
    check(parsed_hits.size() == 1, "parse clang-tidy hit count");
    if (parsed_hits.size() == 1) {
        check(parsed_hits[0].rel_path == "src/a.hpp", "parse clang-tidy rel path");
        check(parsed_hits[0].line == 3, "parse clang-tidy line");
        check(parsed_hits[0].raw == "c.hpp", "parse clang-tidy raw include");
    } else {
        check(false, "parse clang-tidy line");
    }

    // GraphCanvas: 布局 / 搜索跳转 / 边命中与详情 / 拖动 pin
    {
        AnalysisResult graph;
        auto add_node = [](std::vector<FileNode>& nodes, int id, const char* rel, NodeKind kind) {
            FileNode node;
            node.id = id;
            node.rel_path = rel;
            node.abs_path = rel;
            node.directory = rel;
            node.kind = kind;
            nodes.push_back(node);
        };
        add_node(graph.nodes, 0, "src/ui/a.cpp", NodeKind::Source);
        add_node(graph.nodes, 1, "src/ui/b.cpp", NodeKind::Source);
        add_node(graph.nodes, 2, "src/backend/c.cpp", NodeKind::Source);
        add_node(graph.nodes, 3, "test/t.cpp", NodeKind::Source);
        add_node(graph.nodes, 4, "src/backend/d.cpp", NodeKind::Source);
        graph.nodes[0].outgoing = 1;
        graph.nodes[0].incoming = 1;
        graph.nodes[2].incoming = 2;
        graph.nodes[2].outgoing = 1;
        graph.edges.push_back({0, 2, "c.hpp", 10, true, false, false, false,
                               EdgeStatus::Project});
        graph.edges.push_back({2, 0, "a.hpp", 11, true, false, true, false,
                               EdgeStatus::Project});
        graph.edges.push_back({1, 2, "c.hpp", 12, true, true, false, true,
                               EdgeStatus::Project});
        graph.stats.files = static_cast<int>(graph.nodes.size());
        graph.stats.project_edges = static_cast<int>(graph.edges.size());

        GraphCanvas canvas;
        check(!canvas.curved_edges(), "default edges straight");
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        canvas.set_result(&graph);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        check(canvas.item_count() == 3, "graph cluster layout count");
        check(canvas.edge_count() >= 2, "graph cluster edge count");

        canvas.set_layout_mode(GraphCanvas::LayoutMode::Layers);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        check(canvas.item_count() == 3, "graph layer layout count");

        canvas.set_layout_mode(GraphCanvas::LayoutMode::Files);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        check(canvas.item_count() == 5, "graph file layout count");
        check(canvas.edge_count() == 3, "graph file edge count");

        canvas.set_layout_mode(GraphCanvas::LayoutMode::FileLayers);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        check(canvas.item_count() == 5, "graph file layers count");
        check(canvas.edge_count() == 3, "graph file layers edge count");
        float min_center_x = 1.0e9f;
        float max_center_x = -1.0e9f;
        for (int i = 0; i < canvas.item_count(); ++i) {
            const float x = canvas.item_center_view(i).x;
            min_center_x = std::min(min_center_x, x);
            max_center_x = std::max(max_center_x, x);
        }
        check(max_center_x - min_center_x > 20.0f, "file layers creates dependency columns");

        canvas.set_layout_mode(GraphCanvas::LayoutMode::Clusters);
        canvas.set_search("backend");
        check(canvas.focus_next_match(true), "search next match");
        check(canvas.selected_cluster() == "src/backend", "search selects backend cluster");
        canvas.set_search("src");
        check(canvas.focus_next_match(true), "search cycle first");
        const std::string first = canvas.selected_cluster();
        check(canvas.focus_next_match(true), "search cycle next");
        const std::string second = canvas.selected_cluster();
        check(!first.empty() && !second.empty() && first != second, "search cycles matches");
        check(canvas.focus_next_match(false), "search previous");
        check(canvas.selected_cluster() == first, "search previous returns to first");
        canvas.set_search("");
    }

    {
        AnalysisResult two;
        FileNode a;
        a.id = 0;
        a.rel_path = "src/ui/a.cpp";
        a.kind = NodeKind::Source;
        a.outgoing = 1;
        FileNode b;
        b.id = 1;
        b.rel_path = "src/backend/b.cpp";
        b.kind = NodeKind::Source;
        b.incoming = 1;
        two.nodes.push_back(a);
        two.nodes.push_back(b);
        two.edges.push_back({0, 1, "b.hpp", 7, true, true, false, true,
                             EdgeStatus::Project});
        two.stats.files = 2;
        two.stats.project_edges = 1;

        GraphCanvas canvas;
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        canvas.set_result(&two);
        canvas.set_selected_file(0);
        canvas.set_layout_mode(GraphCanvas::LayoutMode::Focus);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        check(canvas.item_count() == 2, "focus layout item count");
        check(canvas.edge_count() == 1, "focus layout edge count");
        int center_idx = -1;
        int target_idx = -1;
        for (int i = 0; i < canvas.item_count(); ++i) {
            if (canvas.item_file_id(i) == 0) center_idx = i;
            if (canvas.item_file_id(i) == 1) target_idx = i;
        }
        check(center_idx >= 0 && target_idx >= 0, "focus item ids");
        if (center_idx >= 0 && target_idx >= 0) {
            const glm::vec2 center0 = canvas.item_center_view(center_idx);
            const glm::vec2 center1 = canvas.item_center_view(target_idx);
            check(std::fabs(center0.x - 400.0f) < 2.0f && std::fabs(center0.y - 300.0f) < 2.0f,
                  "focus selected centered");
            const glm::vec2 mid = (center0 + center1) * 0.5f;
            check(canvas.hit_item_at(mid) < 0, "edge midpoint is not item");
            const int edge_hit = canvas.hit_edge_at(mid);
            check(edge_hit >= 0, "edge hit at midpoint");
            GraphCanvas::EdgeSelection captured;
            bool got_edge = false;
            canvas.set_on_edge_select([&](const GraphCanvas::EdgeSelection& sel) {
                captured = sel;
                got_edge = !sel.from_label.empty();
            });
            canvas.on_mouse_down(mid, 0);
            check(got_edge && canvas.has_edge_selection(), "edge click selects edge");
            check(captured.from_file == 0 && captured.to_file == 1
                      && captured.include_index == 0,
                  "edge selection endpoints and include index");
            if (captured.include_index >= 0
                && captured.include_index < static_cast<int>(two.edges.size())) {
                const IncludeEdge& inc = two.edges[static_cast<std::size_t>(captured.include_index)];
                check(inc.line == 7 && inc.raw == "b.hpp" && inc.conditional
                          && inc.structural_candidate,
                      "edge selection detail fields");
            }
            check(canvas.hit_item_at(center0) == center_idx, "item hit at node center");
            canvas.on_mouse_down(center0, 0);
            check(!canvas.has_edge_selection(), "item click clears edge selection");
            canvas.on_mouse_move(center0 + glm::vec2{20.0f, 0.0f});
            canvas.on_mouse_up(center0 + glm::vec2{20.0f, 0.0f}, 0);
            check(canvas.has_pinned_positions(), "node drag creates pin");
            const glm::vec2 moved = canvas.item_center_view(center_idx);
            check(std::fabs(moved.x - (center0.x + 20.0f)) < 2.5f, "node drag moves node");
            canvas.clear_pinned_positions();
            check(!canvas.has_pinned_positions(), "clear pins");
        }
    }

    // 大图模式：420 节点 / 1200 边，验证布局、缩放、拖拽、选中不崩溃且有降级
    {
        AnalysisResult big;
        const int node_count = 420;
        for (int i = 0; i < node_count; ++i) {
            FileNode node;
            node.id = i;
            node.kind = (i % 5 == 0) ? NodeKind::Header : NodeKind::Source;
            node.rel_path = "src/layer" + std::to_string(i % 12) + "/f"
                + std::to_string(i) + (node.kind == NodeKind::Header ? ".hpp" : ".cpp");
            node.abs_path = node.rel_path;
            node.directory = "src/layer" + std::to_string(i % 12);
            node.in_cycle = (i % 97 == 0);
            node.semantic_unused = (i % 43 == 0) ? 2 : 0;
            node.outgoing = 2;
            node.incoming = 2;
            big.nodes.push_back(node);
        }
        for (int i = 0; i < 1200; ++i) {
            IncludeEdge edge;
            edge.from = i % node_count;
            edge.to = (i * 17 + 3) % node_count;
            edge.raw = "f.hpp";
            edge.line = i + 1;
            edge.conditional = (i % 11 == 0);
            edge.semantic_unused = (i % 31 == 0);
            edge.status = EdgeStatus::Project;
            big.edges.push_back(edge);
        }
        big.stats.files = node_count;
        big.stats.project_edges = 1200;
        const auto start = std::chrono::steady_clock::now();
        GraphCanvas canvas;
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        canvas.set_result(&big);
        canvas.set_layout_mode(GraphCanvas::LayoutMode::Files);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        for (int i = 0; i < 120; ++i) {
            canvas.on_scroll({400.0f, 300.0f}, {0.0f, (i % 2 == 0) ? 1.0f : -1.0f});
        }
        canvas.set_selected_file(0);
        canvas.set_layout_mode(GraphCanvas::LayoutMode::Focus);
        canvas.arrange({{0.0f, 0.0f}, {800.0f, 600.0f}});
        for (int i = 0; i < 40; ++i) {
            canvas.on_mouse_down({400.0f, 300.0f}, 0);
            canvas.on_mouse_move({410.0f, 305.0f});
            canvas.on_mouse_up({410.0f, 305.0f}, 0);
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        check(canvas.edge_count() > 0 && canvas.item_count() > 0, "large graph populated");
        check(elapsed < 5000, "large graph interaction time budget");
        std::printf("test_dep_graph large: nodes=%d edges=%d elapsed=%lldms\n",
                    canvas.item_count(), canvas.edge_count(),
                    static_cast<long long>(elapsed));
    }

    fs::remove_all(root, ec);
    if (g_failed != 0) {
        std::fprintf(stderr, "test_dep_graph failed: %d\n", g_failed);
        return 1;
    }
    std::printf("test_dep_graph: all passed\n");
    return 0;
}
