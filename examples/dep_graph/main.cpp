// dep_graph：仓库级 C/C++ 依赖图与 unused include 分析 demo
//
// 环境变量：
//   COSINE_EXIT_AFTER=秒        Application 冒烟退出
//   COSINE_EXPORT_PNG=路径      离屏导出一帧 PNG
//   COSINE_DEP_GRAPH_SELFTEST=1 不创建窗口，跑一遍结构分析与排除规则自测
#include "demo.hpp"

#include "analysis.hpp"
#include "clang_backend.hpp"
#include "xel_application.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace
{
bool run_self_test()
{
    using namespace dep_graph;
    bool ok = true;
    const auto expect = [&ok](bool condition, const char* name) {
        if (!condition) {
            std::fprintf(stderr, "dep_graph self-test failed: %s\n", name);
            ok = false;
        }
    };

    const std::vector<std::string> defaults = default_excludes();
    expect(matches_exclude("build/debug_asset.hpp", defaults), "exclude build");
    expect(matches_exclude("build-release/generated.hpp", defaults), "exclude build-*");
    expect(matches_exclude("sub/_deps/pkg/header.hpp", defaults), "exclude _deps");
    expect(matches_exclude("assets/data.hpp", defaults), "exclude assets");
    expect(matches_exclude("docs/example.hpp", defaults), "exclude docs");
    expect(matches_exclude("scripts/tool.hpp", defaults), "exclude scripts");
    expect(!matches_exclude("src/ui/node.hpp", defaults), "keep src/ui");
    expect(!matches_exclude("test/test_dep_graph.cpp", defaults), "keep test");
    expect(matches_exclude("examples/dep_graph/main.cpp", defaults), "exclude examples");
    expect(matches_exclude("interpreter/lexer.h", defaults), "exclude interpreter");
    expect(matches_exclude("tools/export_bench/main.cpp", defaults), "exclude tools");

    AnalysisOptions options;
    options.root = default_project_root();
    options.build_dir = "build";
    options.excludes = defaults;
    const AnalysisResult result = analyze(options);
    expect(result.ok, "repository scan ok");
    expect(!result.nodes.empty(), "repository has source/header nodes");
    expect(result.stats.project_edges > 0, "repository has project include edges");
    if (result.ok) {
        std::printf("dep_graph self-test: files=%d project_edges=%d external=%d unresolved=%d "
                    "cycles=%d unused=%d\n",
                    result.stats.files, result.stats.project_edges, result.stats.external_edges,
                    result.stats.unresolved, result.stats.cycles, result.stats.unused_hits);
    }

    if (const char* semantic = std::getenv("COSINE_DEP_GRAPH_SELFTEST_SEMANTIC")) {
        if (semantic[0] != '\0' && semantic[0] != '0') {
            ClangOptions clang;
            clang.root = options.root;
            clang.build_dir = options.build_dir;
            clang.clang_tidy_path = detect_clang_tidy();
            clang.source_files = {"src/cosine/panels/inspector_panel.cpp",
                                  "src/ui/layout/layout_state.cpp"};
            clang.jobs = 2;
            const ClangResult run = run_clang_tidy(clang);
            expect(run.processed == 2, "semantic worker pool processed both sources");
            expect(run.source_results.size() == 2, "semantic source results count");
            std::printf("dep_graph semantic self-test: tool=%s attempted=%d ok=%d hits=%zu "
                        "error=%s\n",
                        clang.clang_tidy_path.empty() ? "(none)" : run.tool_path.c_str(),
                        run.attempted ? 1 : 0, run.ok ? 1 : 0, run.hits.size(),
                        run.error.empty() ? "(none)" : run.error.c_str());
            for (std::size_t i = 0; i < run.warnings.size(); ++i) {
                std::printf("  warning[%zu]: %s\n", i, run.warnings[i].c_str());
            }
            if (!clang.clang_tidy_path.empty()) {
                expect(run.attempted, "semantic attempted");
                expect(run.error.empty(), "semantic run without error");
                expect(!run.hits.empty(), "semantic unused hits found");
            }
        }
    }
    return ok;
}
} // namespace

int main()
{
    if (const char* env = std::getenv("COSINE_DEP_GRAPH_SELFTEST")) {
        if (env[0] != '\0' && env[0] != '0') return run_self_test() ? 0 : 1;
    }

    try {
        xel::Application::Options options;
        options.width = 1360;
        options.height = 860;
        options.title = "dep_graph - cosine";
        xel::Application app{options};
        auto demo = std::make_unique<dep_graph::DepGraphDemo>(app.ui().root(), &app.ui().uisys());

        if (const char* autotest = std::getenv("COSINE_DEP_GRAPH_AUTOTEST")) {
            if (autotest[0] != '\0' && autotest[0] != '0') {
                for (int i = 0; i < 1200 && !demo->analysis_ready(); ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                const bool selected = demo->select_file_by_path("src/cosine/panels/inspector_panel.cpp");
                if (!selected) {
                    std::fprintf(stderr, "dep_graph autotest: selected source missing\n");
                    return 1;
                }
                for (int run = 0; run < 2; ++run) {
                    demo->start_semantic_scan(true);
                    for (int i = 0; i < 6000 && !demo->semantic_done(); ++i) {
                        app.ui().tick(1.0f / 60.0f);
                        demo->update(1.0f / 60.0f);
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                    const auto* result = demo->result();
                    if (!demo->semantic_done() || result == nullptr) {
                        std::fprintf(stderr, "dep_graph autotest: semantic run timed out\n");
                        return 1;
                    }
                    const int hits = result->stats.unused_hits;
                    std::printf("dep_graph autotest run %d: unused=%d cache_hits=%d\n",
                                run + 1, hits, demo->last_semantic_cache_hits());
                    if (hits <= 0) return 1;
                    if (run == 1 && demo->last_semantic_cache_hits() <= 0) return 1;
                }
                if (!demo->focus_file_by_path("src/cosine/panels/inspector_panel.cpp")) {
                    std::fprintf(stderr, "dep_graph autotest: focus selection missing\n");
                    return 1;
                }
                const auto* result = demo->result();
                int edge_index = -1;
                if (result != nullptr) {
                    int selected_id = -1;
                    for (const dep_graph::FileNode& node : result->nodes) {
                        if (node.rel_path == "src/cosine/panels/inspector_panel.cpp") {
                            selected_id = node.id;
                            break;
                        }
                    }
                    for (int i = 0; i < static_cast<int>(result->edges.size()); ++i) {
                        const dep_graph::IncludeEdge& edge = result->edges[static_cast<std::size_t>(i)];
                        if (edge.status != dep_graph::EdgeStatus::Project) continue;
                        if (edge.from == selected_id || edge.to == selected_id) {
                            edge_index = i;
                            break;
                        }
                    }
                }
                if (edge_index < 0 || !demo->select_edge_by_include_index(edge_index)) {
                    std::fprintf(stderr, "dep_graph autotest: focus edge selection failed\n");
                    return 1;
                }
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (!demo->has_edge_selection()) {
                    std::fprintf(stderr, "dep_graph autotest: edge details missing\n");
                    return 1;
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                demo->show_layer_view();
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_LAYER_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                demo->navigate_path("src/backend");
                if (!demo->focus_next_search_match(true) || !demo->focus_next_search_match(true)
                    || !demo->focus_next_search_match(false)) {
                    std::fprintf(stderr, "dep_graph autotest: search cycle failed\n");
                    return 1;
                }
                demo->fit_visible_view();
                demo->focus_selected_file();
                demo->reset_layout_positions();
                demo->navigate_path("");
                if (!demo->set_cluster_collapsed("src/ui", true)
                    || !demo->cluster_collapsed("src/ui")) {
                    std::fprintf(stderr, "dep_graph autotest: collapse cluster failed\n");
                    return 1;
                }
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_COLLAPSED_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                if (!demo->set_cluster_collapsed("src/ui", false)
                    || demo->cluster_collapsed("src/ui")) {
                    std::fprintf(stderr, "dep_graph autotest: expand cluster failed\n");
                    return 1;
                }
                demo->set_aggregate_edges(true);
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_AGGREGATE_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                demo->set_aggregate_edges(false);
                demo->set_curved_edges(false);
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_STRAIGHT_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                demo->set_curved_edges(true);
                demo->show_file_layers_view();
                for (int i = 0; i < 3; ++i) {
                    app.ui().tick(1.0f / 60.0f);
                    demo->update(1.0f / 60.0f);
                }
                if (const char* png = std::getenv("COSINE_DEP_GRAPH_AUTOTEST_FILE_LAYERS_PNG")) {
                    if (png[0] != '\0') {
                        const bool ok = app.save_png(png, 1360, 860);
                        std::printf("%s %s\n", ok ? "exported" : "export failed", png);
                        if (!ok) return 1;
                    }
                }
                std::printf("dep_graph autotest focus: edge_include_index=%d layer/collapse/aggregate/straight/file_layers ok\n",
                            edge_index);
                return 0;
            }
        }

        if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
            for (int i = 0; i < 1200 && !demo->analysis_ready(); ++i) {
                app.ui().tick(1.0f / 60.0f);
                demo->update(1.0f / 60.0f);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            for (int i = 0; i < 8; ++i) {
                app.ui().tick(1.0f / 60.0f);
                demo->update(1.0f / 60.0f);
            }
            const bool ok = app.save_png(png, 1360, 860);
            std::printf("%s %s\n", ok ? "exported" : "export failed", png);
            return ok ? 0 : 1;
        }

        return app.run([&](float dt) { demo->update(dt); });
    } catch (const std::exception& error) {
        std::fprintf(stderr, "fatal: %s\n", error.what());
        return 1;
    }
}
