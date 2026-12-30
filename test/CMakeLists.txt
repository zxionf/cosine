include_directories(${PROJECT_SOURCE_DIR}/src)
include_directories(${PROJECT_SOURCE_DIR}/interpreter)

add_executable(test_ui_table test_ui_table.cpp)
target_link_libraries(test_ui_table PRIVATE cosine_ui)

add_executable(test_ui_debug_window test_ui_debug_window.cpp)
target_link_libraries(test_ui_debug_window PRIVATE cosine_ui)

add_executable(test_ui_tree test_ui_tree.cpp)
target_link_libraries(test_ui_tree PRIVATE cosine_ui)


add_executable(test_ui_menu_bar test_ui_menu_bar.cpp)
target_link_libraries(test_ui_menu_bar PRIVATE cosine_ui)

add_executable(test_ui_dialog test_ui_dialog.cpp)
target_link_libraries(test_ui_dialog PRIVATE cosine_ui)

add_executable(test_ui_tab_view test_ui_tab_view.cpp)
target_link_libraries(test_ui_tab_view PRIVATE cosine_ui)

add_executable(test_text_display test_text_display.cpp)
target_link_libraries(test_text_display PRIVATE cosine_ui)

add_executable(test_ui_text_input test_ui_text_input.cpp)
target_link_libraries(test_ui_text_input PRIVATE cosine_ui)

# 编辑器文档：只编译 document.cpp + cosine_model 不引入 UI/后端
add_executable(test_editor_document
    test_editor_document.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/document.cpp
)
target_include_directories(test_editor_document PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_document PRIVATE cosine_model)

# 编辑器动作：只编译 action.cpp + events
add_executable(test_editor_actions
    test_editor_actions.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/app/action.cpp
)
target_include_directories(test_editor_actions PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_actions PRIVATE cosine_events)

# 右键菜单内容组装：ActionMap → MenuItem（只依赖 action + menu_item 头）
add_executable(test_editor_context_menu
    test_editor_context_menu.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/app/action.cpp
)
target_include_directories(test_editor_context_menu PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_context_menu PRIVATE cosine_events cosine_core)

# 属性检查器：面板分组显隐与空选中引导（不需要窗口）
add_executable(test_editor_inspector
    test_editor_inspector.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/document.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/panels/inspector_panel.cpp
)
target_include_directories(test_editor_inspector PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_inspector PRIVATE cosine_ui cosine_model)

add_executable(test_editor_phase53
    test_editor_phase53.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/document.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/panels/inspector_panel.cpp
)
target_include_directories(test_editor_phase53 PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_phase53 PRIVATE cosine_ui cosine_model)

# 编辑器设置持久化：settings_io 往返
add_executable(test_editor_phaseA
    test_editor_phaseA.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/document.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/views/scene_view.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/views/timeline_view.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/panels/timeline_panel.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/app/export_dialog.cpp
)
target_include_directories(test_editor_phaseA PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_phaseA PRIVATE cosine_ui cosine_model)

add_executable(test_editor_phaseB
    test_editor_phaseB.cpp
)
target_include_directories(test_editor_phaseB PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_phaseB PRIVATE cosine_editor)

add_executable(test_editor_perf_budget
    test_editor_perf_budget.cpp
)
target_include_directories(test_editor_perf_budget PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_perf_budget PRIVATE cosine_editor)

add_executable(test_editor_settings
    test_editor_settings.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/settings/settings_io.cpp
)
target_include_directories(test_editor_settings PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_settings PRIVATE cosine_core)

# 编辑器自动保存 / 崩溃恢复：document + autosave + cosine_model 不引入 UI/后端
add_executable(test_editor_autosave
    test_editor_autosave.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/document.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/document/autosave.cpp
)
target_include_directories(test_editor_autosave PRIVATE ${PROJECT_SOURCE_DIR}/src/cosine)
target_link_libraries(test_editor_autosave PRIVATE cosine_model)

add_executable(test_platform_services test_platform_services.cpp)
target_link_libraries(test_platform_services PRIVATE cosine_platform)
target_compile_definitions(test_platform_services PRIVATE
    COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src")

add_executable(test_example_conventions test_example_conventions.cpp)
target_compile_definitions(test_example_conventions PRIVATE
    COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src")

# pixel_light_studio 资源 override / 默认路径契约
add_executable(test_studio_resource_contract
    test_studio_resource_contract.cpp
    ${PROJECT_SOURCE_DIR}/examples/pixel_light_studio/resource_map.cpp
)
target_include_directories(test_studio_resource_contract PRIVATE
    ${PROJECT_SOURCE_DIR}/examples/pixel_light_studio
    ${STB_INCLUDE_DIR}
)

add_executable(test_ui_dropdown test_ui_dropdown.cpp)
target_link_libraries(test_ui_dropdown PRIVATE cosine_ui)

add_executable(test_ui_scrollbar test_ui_scrollbar.cpp)
target_link_libraries(test_ui_scrollbar PRIVATE cosine_ui)

add_executable(test_ui_widgets test_ui_widgets.cpp)
target_link_libraries(test_ui_widgets PRIVATE cosine_ui)

add_executable(test_ui_theme test_ui_theme.cpp)
target_link_libraries(test_ui_theme PRIVATE cosine_ui)

add_executable(test_ui_style test_ui_style.cpp)
target_link_libraries(test_ui_style PRIVATE cosine_ui)

add_executable(test_ui_node_contract test_ui_node_contract.cpp)
target_link_libraries(test_ui_node_contract PRIVATE cosine_ui)

add_executable(test_ui_state_ownership test_ui_state_ownership.cpp)
target_link_libraries(test_ui_state_ownership PRIVATE cosine_ui)

add_executable(test_ui_tree_contract test_ui_tree_contract.cpp)
target_link_libraries(test_ui_tree_contract PRIVATE cosine_ui)

add_executable(test_ui_visual_state test_ui_visual_state.cpp)
target_link_libraries(test_ui_visual_state PRIVATE cosine_ui)

add_executable(test_ui_measure_cache test_ui_measure_cache.cpp)
target_link_libraries(test_ui_measure_cache PRIVATE cosine_ui)

add_executable(test_ui_semantics test_ui_semantics.cpp)
target_link_libraries(test_ui_semantics PRIVATE cosine_ui)

add_executable(test_ui_architecture test_ui_architecture.cpp)
target_link_libraries(test_ui_architecture PRIVATE cosine_ui)
target_compile_definitions(test_ui_architecture PRIVATE COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# UiRuntime 契约：只链接 cosine_ui（无 backend/vulkan）——测试能编过就证明 UI 运行时不依赖平台
add_executable(test_ui_runtime test_ui_runtime.cpp)
target_link_libraries(test_ui_runtime PRIVATE cosine_ui)

# DisplayScale 是纯值对象：只链接 cosine_text（无 ui、无 backend）
add_executable(test_dep_graph
    test_dep_graph.cpp
    ${PROJECT_SOURCE_DIR}/examples/dep_graph/analysis.cpp
    ${PROJECT_SOURCE_DIR}/examples/dep_graph/clang_backend.cpp
    ${PROJECT_SOURCE_DIR}/examples/dep_graph/graph_view.cpp
)
target_include_directories(test_dep_graph PRIVATE ${PROJECT_SOURCE_DIR}/examples/dep_graph)
target_link_libraries(test_dep_graph PRIVATE cosine_ui Threads::Threads)

add_executable(test_ui_demo
    test_ui_demo.cpp
    ${PROJECT_SOURCE_DIR}/src/platform/asset_path.cpp
    ${PROJECT_SOURCE_DIR}/examples/ui_demo/demo.cpp
    ${PROJECT_SOURCE_DIR}/examples/ui_demo/sections/gallery.cpp
    ${PROJECT_SOURCE_DIR}/examples/ui_demo/sections/layout_page.cpp
    ${PROJECT_SOURCE_DIR}/examples/ui_demo/sections/overlay_page.cpp
)
target_include_directories(test_ui_demo PRIVATE
    ${PROJECT_SOURCE_DIR}/examples/ui_demo
    ${PROJECT_SOURCE_DIR}/examples/ui_demo/sections
)
target_link_libraries(test_ui_demo PRIVATE cosine_ui)

# MTSDF 图集图标端到端（需要 GPU）
add_executable(test_graphics_sdf_icon test_graphics_sdf_icon.cpp)
target_link_libraries(test_graphics_sdf_icon PRIVATE cosine_app)
target_compile_definitions(test_graphics_sdf_icon PRIVATE COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

add_executable(test_ui_pixel_grid test_ui_pixel_grid.cpp)
target_link_libraries(test_ui_pixel_grid PRIVATE cosine_text)

add_executable(test_graphics_sdf test_graphics_sdf.cpp)
target_link_libraries(test_graphics_sdf PRIVATE cosine_text Vulkan::Vulkan)

# graphics_demo 的纯逻辑测试（相机/画布/场景） 无窗口无 GPU
file(GLOB GRAPHICS_DEMO_PAGES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo/pages/*.cpp)
add_executable(test_graphics_demo
    test_graphics_demo.cpp
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo/canvas.cpp
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo/scene.cpp
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo/sdf.cpp
    ${GRAPHICS_DEMO_PAGES}
)
target_include_directories(test_graphics_demo PRIVATE
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo
    ${PROJECT_SOURCE_DIR}/examples/graphics_demo/pages
)
target_compile_definitions(test_graphics_demo PRIVATE COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(test_graphics_demo PRIVATE cosine_text)

add_executable(test_multi_window test_multi_window.cpp)
target_link_libraries(test_multi_window PRIVATE cosine_app)
# 示例 cube 的纯逻辑：三轴旋转 / 投影 / 背面剔除 / 深度排序（不需窗口与 GPU）
add_executable(test_example_cube
    test_example_cube.cpp
    ${PROJECT_SOURCE_DIR}/examples/cube/cube.cpp
)
target_include_directories(test_example_cube PRIVATE ${PROJECT_SOURCE_DIR}/examples/cube)
target_link_libraries(test_example_cube PRIVATE cosine_text)

# 示例 scene3d 的纯逻辑：程序化几何 / 高度图 / 绕序（不需 GPU）
add_executable(test_example_scene3d test_example_scene3d.cpp)
target_include_directories(test_example_scene3d PRIVATE ${PROJECT_SOURCE_DIR}/examples/scene3d)
target_link_libraries(test_example_scene3d PRIVATE cosine_text)

# 示例 city 的纯逻辑：城市规划 / 体素绕序 / 正交投影契约（不含 GPU）
add_executable(test_example_city test_example_city.cpp)
target_include_directories(test_example_city PRIVATE ${PROJECT_SOURCE_DIR}/examples/city)
target_link_libraries(test_example_city PRIVATE cosine_graphics)

# 示例 node_editor 的图模型 + 画布交互（不含 GPU）
add_executable(test_example_node_editor
    test_example_node_editor.cpp
    ${PROJECT_SOURCE_DIR}/examples/node_editor/graph.cpp
    ${PROJECT_SOURCE_DIR}/examples/node_editor/node_canvas.cpp
)
target_include_directories(test_example_node_editor PRIVATE ${PROJECT_SOURCE_DIR}/examples/node_editor)
target_link_libraries(test_example_node_editor PRIVATE cosine_ui)

# 示例 noise 的参数映射与预设（不含 GPU）
add_executable(test_example_noise test_example_noise.cpp)
target_include_directories(test_example_noise PRIVATE ${PROJECT_SOURCE_DIR}/examples/noise)
target_link_libraries(test_example_noise PRIVATE cosine_graphics)

# 示例 normals 的 CPU 几何与法线贴图生成（不含 GPU）
add_executable(test_example_normals test_example_normals.cpp)
target_include_directories(test_example_normals PRIVATE ${PROJECT_SOURCE_DIR}/examples/normals)
target_link_libraries(test_example_normals PRIVATE cosine_graphics)

# 示例 lighting 的方向换算与预设（不含 GPU）
add_executable(test_example_lighting test_example_lighting.cpp)
target_include_directories(test_example_lighting PRIVATE ${PROJECT_SOURCE_DIR}/examples/lighting)
target_link_libraries(test_example_lighting PRIVATE cosine_graphics)

add_executable(test_display_scale test_display_scale.cpp)
target_link_libraries(test_display_scale PRIVATE cosine_text)

add_executable(test_ui_transition test_ui_transition.cpp)
target_link_libraries(test_ui_transition PRIVATE cosine_ui)

add_executable(test_ui_pointer_events test_ui_pointer_events.cpp)
target_link_libraries(test_ui_pointer_events PRIVATE cosine_ui)

add_executable(test_ui_scroll_snap test_ui_scroll_snap.cpp)
target_link_libraries(test_ui_scroll_snap PRIVATE cosine_ui)

add_executable(test_ui_focus_order test_ui_focus_order.cpp)
target_link_libraries(test_ui_focus_order PRIVATE cosine_ui)

add_executable(test_ui_drag_feedback test_ui_drag_feedback.cpp)
target_link_libraries(test_ui_drag_feedback PRIVATE cosine_ui)

add_executable(test_ui_progress test_ui_progress.cpp)
target_link_libraries(test_ui_progress PRIVATE cosine_ui)

add_executable(test_ui_slider test_ui_slider.cpp)
target_link_libraries(test_ui_slider PRIVATE cosine_ui)

add_executable(test_ui_submenu test_ui_submenu.cpp)
target_link_libraries(test_ui_submenu PRIVATE cosine_ui)

add_executable(test_ui_context_menu test_ui_context_menu.cpp)
target_link_libraries(test_ui_context_menu PRIVATE cosine_ui)

add_executable(test_version test_version.cpp)
target_include_directories(test_version PRIVATE ${COSINE_GENERATED_DIR})

add_executable(test_asset_path test_asset_path.cpp ${PROJECT_SOURCE_DIR}/src/platform/asset_path.cpp)
target_compile_definitions(test_asset_path PRIVATE COSINE_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets")

add_executable(test_key_code test_key_code.cpp)

add_executable(test_ui_context test_ui_context.cpp)
target_link_libraries(test_ui_context PRIVATE cosine_ui)

add_executable(test_render_target test_render_target.cpp)

add_executable(test_export_pipeline test_export_pipeline.cpp)
target_link_libraries(test_export_pipeline PRIVATE cosine_app)

add_executable(test_video_export test_video_export.cpp)
target_link_libraries(test_video_export PRIVATE cosine_app)
target_link_libraries(test_render_target PRIVATE Vulkan::Vulkan)

add_executable(test_input_script test_input_script.cpp)
target_link_libraries(test_input_script PRIVATE cosine_ui cosine_export)

add_executable(test_audio_export test_audio_export.cpp)
target_link_libraries(test_audio_export PRIVATE cosine_export)

add_executable(test_export_phase4 test_export_phase4.cpp)
target_link_libraries(test_export_phase4 PRIVATE cosine_export)

add_executable(test_export_session test_export_session.cpp)
target_link_libraries(test_export_session PRIVATE cosine_app)

add_executable(test_export_e2e_phaseB test_export_e2e_phaseB.cpp)
target_link_libraries(test_export_e2e_phaseB PRIVATE cosine_app)

add_executable(testglfwinit testglfwinit.cpp)
target_link_libraries(testglfwinit PRIVATE glfw)

add_executable(test_ui_layout test_ui_layout.cpp)
target_link_libraries(test_ui_layout PRIVATE cosine_ui)

add_executable(test_ui_grid test_ui_grid.cpp)
target_link_libraries(test_ui_grid PRIVATE cosine_ui)

add_executable(test_ui_wrap test_ui_wrap.cpp)
target_link_libraries(test_ui_wrap PRIVATE cosine_ui)

add_executable(test_ui_percent_aspect test_ui_percent_aspect.cpp)
target_link_libraries(test_ui_percent_aspect PRIVATE cosine_ui)

add_executable(test_ui_absolute_zindex test_ui_absolute_zindex.cpp)
target_link_libraries(test_ui_absolute_zindex PRIVATE cosine_ui)

add_executable(test_ui_image test_ui_image.cpp)
target_link_libraries(test_ui_image PRIVATE cosine_ui)

add_executable(test_ui_scene_view
    test_ui_scene_view.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/views/scene_view.cpp
)
target_link_libraries(test_ui_scene_view PRIVATE cosine_ui cosine_model)

add_executable(test_ui_smooth_scroll test_ui_smooth_scroll.cpp)
target_link_libraries(test_ui_smooth_scroll PRIVATE cosine_ui)

add_executable(test_anim_easing test_anim_easing.cpp)
target_link_libraries(test_anim_easing PRIVATE cosine_model)

add_executable(test_anim_scene test_anim_scene.cpp)
target_link_libraries(test_anim_scene PRIVATE cosine_model)

add_executable(test_anim_property test_anim_property.cpp)
target_link_libraries(test_anim_property PRIVATE cosine_model)

add_executable(test_anim_timeline test_anim_timeline.cpp)
target_link_libraries(test_anim_timeline PRIVATE cosine_model)

add_executable(test_anim_player test_anim_player.cpp)
target_link_libraries(test_anim_player PRIVATE cosine_model)

add_executable(test_anim_serialize test_anim_serialize.cpp)
target_link_libraries(test_anim_serialize PRIVATE cosine_model)

add_executable(test_anim_command test_anim_command.cpp)
target_link_libraries(test_anim_command PRIVATE cosine_model)

add_executable(test_font_atlas_space test_font_atlas_space.cpp)
target_link_libraries(test_font_atlas_space PRIVATE cosine_text)

add_executable(test_ui_label_measure test_ui_label_measure.cpp)
target_link_libraries(test_ui_label_measure PRIVATE cosine_ui cosine_text)

add_executable(test_ui_drag_float test_ui_drag_float.cpp)
target_link_libraries(test_ui_drag_float PRIVATE cosine_ui cosine_text)

add_executable(test_ui_color_input test_ui_color_input.cpp)
target_link_libraries(test_ui_color_input PRIVATE cosine_ui cosine_text)

add_executable(test_ui_ime test_ui_ime.cpp)
target_link_libraries(test_ui_ime PRIVATE cosine_ui)

add_executable(test_ui_phase56 test_ui_phase56.cpp)
target_link_libraries(test_ui_phase56 PRIVATE cosine_ui cosine_text)

add_executable(test_ui_timeline_view
    test_ui_timeline_view.cpp
    ${PROJECT_SOURCE_DIR}/src/cosine/views/timeline_view.cpp
)
target_link_libraries(test_ui_timeline_view PRIVATE cosine_ui cosine_model cosine_text)

add_executable(test_ui_splitter test_ui_splitter.cpp)
target_link_libraries(test_ui_splitter PRIVATE cosine_ui cosine_text)

add_executable(test_ui_preview_ruler test_ui_preview_ruler.cpp)
target_link_libraries(test_ui_preview_ruler PRIVATE cosine_ui cosine_text)

add_executable(test_ui_file_browser test_ui_file_browser.cpp)
target_link_libraries(test_ui_file_browser PRIVATE cosine_ui cosine_text)

add_executable(test_ui_window test_ui_window.cpp)
target_link_libraries(test_ui_window PRIVATE cosine_ui cosine_text)

add_executable(test_ui_dispatch test_ui_dispatch.cpp)
target_link_libraries(test_ui_dispatch PRIVATE cosine_ui cosine_text)

add_executable(test_ui_layer test_ui_layer.cpp)
target_link_libraries(test_ui_layer PRIVATE cosine_ui)

add_executable(test_ui_modal test_ui_modal.cpp)
target_link_libraries(test_ui_modal PRIVATE cosine_ui)

add_executable(test_ui_scale test_ui_scale.cpp)
target_link_libraries(test_ui_scale PRIVATE cosine_ui)

# 整页像素快照（Table）：与 test_ui_style_snapshot 分工——
# 那个测控件矩阵的样式回归 这个测一整页（含滚动行、斑马纹）的像素漂移
add_executable(test_ui_render_snapshot test_ui_render_snapshot.cpp)
target_link_libraries(test_ui_render_snapshot PRIVATE cosine_app)

# 3D 管线的几何契约：投影/视口/朝向/剔除 需要 Vulkan
add_executable(test_graphics_scene3d test_graphics_scene3d.cpp)
target_link_libraries(test_graphics_scene3d PRIVATE cosine_app)

# 程序化噪声管线的契约：类型/合成/显示分发 / 确定性 / 平铺（需要 Vulkan）
add_executable(test_graphics_noise test_graphics_noise.cpp)
target_link_libraries(test_graphics_noise PRIVATE cosine_app)

add_executable(test_graphics_normals test_graphics_normals.cpp)
target_link_libraries(test_graphics_normals PRIVATE cosine_app)

add_executable(test_graphics_lighting test_graphics_lighting.cpp)
target_link_libraries(test_graphics_lighting PRIVATE cosine_app)

# 纹理槽生命周期与句柄契约：分配/回收/世代/预算 需要 Vulkan
add_executable(test_graphics_texture test_graphics_texture.cpp)
target_link_libraries(test_graphics_texture PRIVATE cosine_app)

# 拖动缩放的实时重画契约：update 与绘制解耦 + WM_PAINT 重画 需要窗口与 Vulkan
add_executable(test_window_resize_repaint test_window_resize_repaint.cpp)
target_link_libraries(test_window_resize_repaint PRIVATE cosine_app)

# 样式快照安全网（UI-38）：语义断言进 ctest；像素/哈希部分无 Vulkan 时自行 skip
add_executable(test_ui_style_snapshot test_ui_style_snapshot.cpp)
target_link_libraries(test_ui_style_snapshot PRIVATE cosine_app)

add_executable(test_ui_scroll_measure test_ui_scroll_measure.cpp)
target_link_libraries(test_ui_scroll_measure PRIVATE cosine_ui)

add_executable(test_ui_pixel_inspector test_ui_pixel_inspector.cpp)
target_link_libraries(test_ui_pixel_inspector PRIVATE cosine_ui)

add_executable(test_ui_layout_contract test_ui_layout_contract.cpp)
target_link_libraries(test_ui_layout_contract PRIVATE cosine_ui cosine_text)

add_executable(test_ui_layout_probe test_ui_layout_probe.cpp)
target_link_libraries(test_ui_layout_probe PRIVATE cosine_ui cosine_text)

add_executable(test_ui_main_axis test_ui_main_axis.cpp)
target_link_libraries(test_ui_main_axis PRIVATE cosine_ui cosine_text)

add_executable(test_ui_theme_relayout test_ui_theme_relayout.cpp)
target_link_libraries(test_ui_theme_relayout PRIVATE cosine_ui cosine_text)

# UI-42：主题可变性边界（per-context revision、多 root 隔离）
add_executable(test_ui_theme_boundary test_ui_theme_boundary.cpp)
target_link_libraries(test_ui_theme_boundary PRIVATE cosine_ui cosine_text)
add_executable(test_ui_scroll_state test_ui_scroll_state.cpp)
target_link_libraries(test_ui_scroll_state PRIVATE cosine_ui)

add_executable(test_ui_list_view test_ui_list_view.cpp)
target_link_libraries(test_ui_list_view PRIVATE cosine_ui)

add_executable(test_font_atlas_metrics test_font_atlas_metrics.cpp)
target_link_libraries(test_font_atlas_metrics PRIVATE cosine_text)

add_executable(test_graphics_opacity test_graphics_opacity.cpp)
target_link_libraries(test_graphics_opacity PRIVATE cosine_text)

add_executable(test_graphics_primitive_policy test_graphics_primitive_policy.cpp)
target_link_libraries(test_graphics_primitive_policy PRIVATE cosine_text)

add_executable(test_primitive_snapshot test_primitive_snapshot.cpp)
target_link_libraries(test_primitive_snapshot PRIVATE cosine_app)

add_executable(test_primitive_scale_snapshot test_primitive_scale_snapshot.cpp)
target_link_libraries(test_primitive_scale_snapshot PRIVATE cosine_app)

# 3D 网格：纯 CPU 数据 无需 GPU
add_executable(test_graphics_mesh test_graphics_mesh.cpp)
target_link_libraries(test_graphics_mesh PRIVATE cosine_text)

add_executable(test_font_atlas_dpi test_font_atlas_dpi.cpp)
target_link_libraries(test_font_atlas_dpi PRIVATE cosine_text)

add_executable(test_ui_events test_ui_events.cpp)
target_link_libraries(test_ui_events PRIVATE cosine_ui)

add_executable(test_ui_controls test_ui_controls.cpp)
target_link_libraries(test_ui_controls PRIVATE cosine_ui)

add_executable(test_text test_text.cpp)
target_include_directories(test_text PRIVATE
    ${PROJECT_SOURCE_DIR}/src
    ${STB_INCLUDE_DIR}
)
target_link_libraries(test_text PRIVATE cosine_ui)

file(GLOB_RECURSE interpreter_test
    ${PROJECT_SOURCE_DIR}/interpreter/*.cpp
)
list(FILTER interpreter_test EXCLUDE REGEX "main.cpp")

# interpreter 测试源复用：token/lexer 只编译一次 三个 target 共享对象
add_library(interpreter_test_support OBJECT ${interpreter_test})
target_include_directories(interpreter_test_support PRIVATE
    ${PROJECT_SOURCE_DIR}/interpreter
)

add_executable(test_interpreter_token test_interpreter_token.cpp $<TARGET_OBJECTS:interpreter_test_support>)
add_executable(test_intepreter_tree_structure test_intepreter_tree_structure.cpp $<TARGET_OBJECTS:interpreter_test_support>)
add_executable(test_intepreter_tree_evaluator test_intepreter_tree_evaluator.cpp $<TARGET_OBJECTS:interpreter_test_support>)

# 测试不使用 C++ modules；显式关闭 避免额外 CXX_SCAN 进程和 -fmodules-ts 开销
set(COSINE_TEST_TARGETS
    testglfwinit
    test_ui_layout
    test_ui_grid
    test_ui_wrap
    test_ui_percent_aspect
    test_ui_absolute_zindex
    test_ui_image
    test_ui_scene_view
    test_ui_smooth_scroll
    test_anim_easing
    test_anim_scene
    test_anim_property
    test_anim_timeline
    test_anim_player
    test_anim_serialize
    test_anim_command
    test_font_atlas_space
    test_ui_label_measure
    test_ui_drag_float
    test_ui_color_input
    test_ui_ime
    test_ui_phase56
    test_ui_timeline_view
    test_ui_splitter
    test_ui_preview_ruler
    test_ui_file_browser
    test_ui_window
    test_ui_dispatch
    test_ui_layer
    test_ui_modal
    test_ui_scale
    test_ui_scroll_measure
    test_ui_pixel_inspector
    test_ui_layout_contract
    test_ui_layout_probe
    test_ui_main_axis
    test_ui_theme_relayout
    test_ui_theme_boundary
    test_ui_scroll_state
    test_ui_list_view
    test_font_atlas_metrics
    test_graphics_opacity
    test_graphics_primitive_policy
    test_primitive_snapshot
    test_graphics_mesh
    test_font_atlas_dpi
    test_ui_events
    test_ui_controls
    test_text
    test_render_target
    test_export_pipeline
    test_video_export
    test_input_script
    test_audio_export
    test_export_phase4
    test_export_session
    test_export_e2e_phaseB
    test_ui_context
    test_key_code
    test_asset_path
    test_version
    test_ui_theme
    test_ui_style
    test_ui_node_contract
    test_ui_state_ownership
    test_ui_tree_contract
    test_ui_visual_state
    test_ui_measure_cache
    test_ui_semantics
    test_ui_architecture
    test_ui_runtime
    test_display_scale
    test_graphics_demo
    test_graphics_sdf
    test_ui_pixel_grid
    test_graphics_sdf_icon
    test_multi_window
    test_example_cube
    test_example_scene3d
    test_example_city
    test_example_node_editor
    test_example_noise
    test_example_normals
    test_example_lighting
    test_ui_demo
    test_ui_transition
    test_ui_style_snapshot
    test_ui_render_snapshot
    test_ui_pointer_events
    test_ui_scroll_snap
    test_ui_focus_order
    test_ui_drag_feedback
    test_ui_progress
    test_ui_slider
    test_ui_submenu
    test_ui_context_menu
    test_ui_widgets
    test_ui_scrollbar
    test_ui_dropdown
    test_ui_text_input
    test_text_display
    test_ui_tab_view
    test_ui_dialog
    test_ui_menu_bar
    test_ui_table
    test_ui_debug_window
    test_ui_tree
    test_editor_document
    test_editor_actions
    test_editor_context_menu
    test_editor_inspector
    test_editor_phase53
    test_editor_phaseA
    test_editor_phaseB
    test_editor_perf_budget
    test_editor_settings
    test_editor_autosave
    test_studio_resource_contract
    test_platform_services
    test_example_conventions
    test_dep_graph
    test_interpreter_token
    test_intepreter_tree_structure
    test_intepreter_tree_evaluator
)
set_target_properties(${COSINE_TEST_TARGETS} PROPERTIES CXX_SCAN_FOR_MODULES OFF)

# 测试断言必须在 Release 下也生效（UI-45）
# 背景：ctest 用 Release 构建 `NDEBUG` 会把 <cassert> 的 assert 展开成 ((void)0)
# 连表达式都不求值——曾有 63 个测试文件、1939 条断言完全不执行
# 连"引用了已删除的成员"这种编译期错误都被掩盖
# -UNDEBUG 只作用于测试 target 不影响库与示例
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(COSINE_TEST_NDEBUG_FLAG -UNDEBUG)
elseif(MSVC)
    set(COSINE_TEST_NDEBUG_FLAG /UNDEBUG)
else()
    set(COSINE_TEST_NDEBUG_FLAG "")
endif()
if(COSINE_TEST_NDEBUG_FLAG)
    foreach(test_target IN LISTS COSINE_TEST_TARGETS)
        target_compile_options(${test_target} PRIVATE ${COSINE_TEST_NDEBUG_FLAG})
    endforeach()
endif()

# PCH 实验：先覆盖三个代表性 UI 测试 测量 clean 构建收益
foreach(pch_test IN ITEMS test_ui_layout test_ui_controls test_text)
    target_precompile_headers(${pch_test} PRIVATE
        <algorithm>
        <cstdint>
        <format>
        <memory>
        <optional>
        <string>
        <vector>
        <glm/glm.hpp>
        ${PROJECT_SOURCE_DIR}/src/ui/node.hpp
        ${PROJECT_SOURCE_DIR}/src/ui/style/theme.hpp
    )
endforeach()

add_test(NAME ui_layout COMMAND test_ui_layout)
add_test(NAME ui_grid COMMAND test_ui_grid)
add_test(NAME ui_wrap COMMAND test_ui_wrap)
add_test(NAME ui_percent_aspect COMMAND test_ui_percent_aspect)
add_test(NAME ui_absolute_zindex COMMAND test_ui_absolute_zindex)
add_test(NAME ui_image COMMAND test_ui_image)
add_test(NAME ui_scene_view COMMAND test_ui_scene_view)
add_test(NAME ui_smooth_scroll COMMAND test_ui_smooth_scroll)
add_test(NAME anim_easing COMMAND test_anim_easing)
add_test(NAME anim_scene COMMAND test_anim_scene)
add_test(NAME anim_property COMMAND test_anim_property)
add_test(NAME anim_timeline COMMAND test_anim_timeline)
add_test(NAME anim_player COMMAND test_anim_player)
add_test(NAME anim_serialize COMMAND test_anim_serialize)
add_test(NAME anim_command COMMAND test_anim_command)
add_test(NAME font_atlas_space COMMAND test_font_atlas_space)
add_test(NAME ui_label_measure COMMAND test_ui_label_measure)
add_test(NAME ui_drag_float COMMAND test_ui_drag_float)
add_test(NAME ui_color_input COMMAND test_ui_color_input)
add_test(NAME ui_ime COMMAND test_ui_ime)
add_test(NAME ui_phase56 COMMAND test_ui_phase56)
add_test(NAME ui_timeline_view COMMAND test_ui_timeline_view)
add_test(NAME ui_splitter COMMAND test_ui_splitter)
add_test(NAME ui_preview_ruler COMMAND test_ui_preview_ruler)
add_test(NAME ui_file_browser COMMAND test_ui_file_browser)
add_test(NAME ui_window COMMAND test_ui_window)
add_test(NAME ui_dispatch COMMAND test_ui_dispatch)
add_test(NAME ui_layer COMMAND test_ui_layer)
add_test(NAME ui_modal COMMAND test_ui_modal)
add_test(NAME ui_scale COMMAND test_ui_scale)
add_test(NAME ui_scroll_measure COMMAND test_ui_scroll_measure)
add_test(NAME ui_pixel_inspector COMMAND test_ui_pixel_inspector)
add_test(NAME ui_layout_contract COMMAND test_ui_layout_contract)
add_test(NAME ui_layout_probe COMMAND test_ui_layout_probe)
add_test(NAME ui_main_axis COMMAND test_ui_main_axis)
add_test(NAME ui_theme_relayout COMMAND test_ui_theme_relayout)
add_test(NAME ui_theme_boundary COMMAND test_ui_theme_boundary)
add_test(NAME ui_scroll_state COMMAND test_ui_scroll_state)
add_test(NAME ui_list_view COMMAND test_ui_list_view)
add_test(NAME font_atlas_metrics COMMAND test_font_atlas_metrics)
add_test(NAME graphics_opacity COMMAND test_graphics_opacity)
add_test(NAME graphics_primitive_policy COMMAND test_graphics_primitive_policy)
add_test(NAME primitive_snapshot COMMAND test_primitive_snapshot)
add_test(NAME primitive_scale_snapshot COMMAND test_primitive_scale_snapshot)
add_test(NAME graphics_mesh COMMAND test_graphics_mesh)
add_test(NAME font_atlas_dpi COMMAND test_font_atlas_dpi)
add_test(NAME ui_events COMMAND test_ui_events)
add_test(NAME interpreter_token COMMAND test_interpreter_token)
add_test(NAME interpreter_tree_structure COMMAND test_intepreter_tree_structure)
add_test(NAME interpreter_tree_evaluator COMMAND test_intepreter_tree_evaluator)

set_tests_properties(
    interpreter_token
    interpreter_tree_structure
    interpreter_tree_evaluator
    PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)

add_test(NAME ui_controls COMMAND test_ui_controls)
add_test(NAME render_target COMMAND test_render_target)
add_test(NAME export_pipeline COMMAND test_export_pipeline)
add_test(NAME video_export COMMAND test_video_export)
add_test(NAME input_script COMMAND test_input_script)
add_test(NAME audio_export COMMAND test_audio_export)
add_test(NAME export_phase4 COMMAND test_export_phase4)
add_test(NAME export_session COMMAND test_export_session)
add_test(NAME export_e2e_phaseB COMMAND test_export_e2e_phaseB)
add_test(NAME ui_context COMMAND test_ui_context)
add_test(NAME key_code COMMAND test_key_code)
add_test(NAME asset_path COMMAND test_asset_path)
add_test(NAME version COMMAND test_version)
add_test(NAME ui_theme COMMAND test_ui_theme)
add_test(NAME ui_style COMMAND test_ui_style)
add_test(NAME ui_node_contract COMMAND test_ui_node_contract)
add_test(NAME ui_state_ownership COMMAND test_ui_state_ownership)
add_test(NAME ui_tree_contract COMMAND test_ui_tree_contract)
add_test(NAME ui_visual_state COMMAND test_ui_visual_state)
add_test(NAME ui_measure_cache COMMAND test_ui_measure_cache)
add_test(NAME ui_semantics COMMAND test_ui_semantics)
add_test(NAME ui_architecture COMMAND test_ui_architecture)
add_test(NAME ui_runtime COMMAND test_ui_runtime)
add_test(NAME display_scale COMMAND test_display_scale)
add_test(NAME graphics_demo COMMAND test_graphics_demo)
add_test(NAME graphics_sdf COMMAND test_graphics_sdf)
add_test(NAME ui_pixel_grid COMMAND test_ui_pixel_grid)
add_test(NAME graphics_sdf_icon COMMAND test_graphics_sdf_icon)
add_test(NAME ui_demo COMMAND test_ui_demo)
add_test(NAME ui_transition COMMAND test_ui_transition)
add_test(NAME ui_style_snapshot COMMAND test_ui_style_snapshot)
add_test(NAME ui_render_snapshot COMMAND test_ui_render_snapshot)
add_test(NAME graphics_scene3d COMMAND test_graphics_scene3d)
add_test(NAME graphics_noise COMMAND test_graphics_noise)
add_test(NAME graphics_normals COMMAND test_graphics_normals)
add_test(NAME graphics_lighting COMMAND test_graphics_lighting)
add_test(NAME graphics_texture COMMAND test_graphics_texture)
add_test(NAME window_resize_repaint COMMAND test_window_resize_repaint)
add_test(NAME multi_window COMMAND test_multi_window)
add_test(NAME example_cube COMMAND test_example_cube)
add_test(NAME example_scene3d COMMAND test_example_scene3d)
add_test(NAME example_city COMMAND test_example_city)
add_test(NAME example_node_editor COMMAND test_example_node_editor)
add_test(NAME example_noise COMMAND test_example_noise)
add_test(NAME example_normals COMMAND test_example_normals)
add_test(NAME example_lighting COMMAND test_example_lighting)
add_test(NAME ui_pointer_events COMMAND test_ui_pointer_events)
add_test(NAME ui_scroll_snap COMMAND test_ui_scroll_snap)
add_test(NAME ui_focus_order COMMAND test_ui_focus_order)
add_test(NAME ui_drag_feedback COMMAND test_ui_drag_feedback)
add_test(NAME ui_progress COMMAND test_ui_progress)
add_test(NAME ui_slider COMMAND test_ui_slider)
add_test(NAME ui_submenu COMMAND test_ui_submenu)
add_test(NAME ui_context_menu COMMAND test_ui_context_menu)
add_test(NAME ui_widgets COMMAND test_ui_widgets)
add_test(NAME ui_scrollbar COMMAND test_ui_scrollbar)
add_test(NAME ui_dropdown COMMAND test_ui_dropdown)
add_test(NAME ui_text_input COMMAND test_ui_text_input)
add_test(NAME editor_document COMMAND test_editor_document)
add_test(NAME editor_autosave COMMAND test_editor_autosave)
add_test(NAME studio_resource_contract COMMAND test_studio_resource_contract)
add_test(NAME platform_services COMMAND test_platform_services)
add_test(NAME example_conventions COMMAND test_example_conventions)
add_test(NAME dep_graph COMMAND test_dep_graph)
add_test(NAME editor_actions COMMAND test_editor_actions)
add_test(NAME editor_context_menu COMMAND test_editor_context_menu)
add_test(NAME editor_inspector COMMAND test_editor_inspector)
add_test(NAME editor_phase53 COMMAND test_editor_phase53)
add_test(NAME editor_phaseA COMMAND test_editor_phaseA)
add_test(NAME editor_phaseB COMMAND test_editor_phaseB)
add_test(NAME editor_perf_budget COMMAND test_editor_perf_budget)
add_test(NAME editor_settings COMMAND test_editor_settings)
add_test(NAME text_display COMMAND test_text_display)
add_test(NAME ui_tab_view COMMAND test_ui_tab_view)
add_test(NAME ui_dialog COMMAND test_ui_dialog)
add_test(NAME ui_menu_bar COMMAND test_ui_menu_bar)
add_test(NAME ui_table COMMAND test_ui_table)
add_test(NAME ui_debug_window COMMAND test_ui_debug_window)
add_test(NAME ui_tree COMMAND test_ui_tree)
add_test(NAME text_utf8 COMMAND test_text)

if(TARGET code_editor)
    add_test(NAME example_code_editor_selftest COMMAND $<TARGET_FILE:code_editor>)
    set_tests_properties(example_code_editor_selftest PROPERTIES
        ENVIRONMENT "COSINE_EDITOR_SELFTEST=1")
    add_test(NAME example_code_editor_window COMMAND $<TARGET_FILE:code_editor>)
    set_tests_properties(example_code_editor_window PROPERTIES
        ENVIRONMENT "COSINE_EDITOR_AUTOTEST=1")
endif()
if(TARGET markdown_viewer)
    add_test(NAME example_markdown_selftest COMMAND $<TARGET_FILE:markdown_viewer>)
    set_tests_properties(example_markdown_selftest PROPERTIES
        ENVIRONMENT "COSINE_MARKDOWN_SELFTEST=1")
endif()
if(TARGET dep_graph)
    add_test(NAME example_dep_graph_selftest COMMAND $<TARGET_FILE:dep_graph>)
    set_tests_properties(example_dep_graph_selftest PROPERTIES
        ENVIRONMENT "COSINE_DEP_GRAPH_SELFTEST=1")
endif()

foreach(test_target IN LISTS COSINE_TEST_TARGETS)
    cosine_apply_sanitizers(${test_target})
endforeach()


