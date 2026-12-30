#include "analysis.hpp"
#include "clang_backend.hpp"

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

    fs::remove_all(root, ec);
    if (g_failed != 0) {
        std::fprintf(stderr, "test_dep_graph failed: %d\n", g_failed);
        return 1;
    }
    std::printf("test_dep_graph: all passed\n");
    return 0;
}
