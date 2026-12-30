# 示例程序：每个都是「建树 + app.run()」的最小外壳 主循环在 Application 内
#
# UI 展示台：三页控件总览（控件 gallery 布局 layout 浮层 overlay）
add_executable(ui_demo
    ui_demo/main.cpp
    ui_demo/demo.cpp
    ui_demo/sections/gallery.cpp
    ui_demo/sections/layout_page.cpp
    ui_demo/sections/overlay_page.cpp
)
target_link_libraries(ui_demo PRIVATE cosine_app)
target_include_directories(ui_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_demo
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_demo/sections
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(ui_demo PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(ui_demo shaders copy_assets)

# 图形实验台：不依赖 UI 只通过 RenderBackend + FontAtlas 画图元与 HUD
# 新增一页 = 在 pages/ 下加一个 .cpp + 在 pages.hpp 声明 + 在 scene.cpp 注册
file(GLOB GRAPHICS_DEMO_PAGES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/graphics_demo/pages/*.cpp)
add_executable(graphics_demo
    graphics_demo/main.cpp
    graphics_demo/demo.cpp
    graphics_demo/canvas.cpp
    graphics_demo/scene.cpp
    graphics_demo/sdf.cpp
    ${GRAPHICS_DEMO_PAGES}
)
target_link_libraries(graphics_demo PRIVATE cosine_app)
target_include_directories(graphics_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/graphics_demo
    ${CMAKE_CURRENT_SOURCE_DIR}/graphics_demo/pages
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(graphics_demo PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(graphics_demo shaders copy_assets)

# 字体实验室（EX-6）：字符串预览、字号、文字调试与测量
add_executable(font_lab
    font_lab/main.cpp
)
target_link_libraries(font_lab PRIVATE cosine_app)
target_include_directories(font_lab PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/font_lab
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(font_lab PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(font_lab shaders copy_assets)

# moss: 手写冒烟用例（Window → Panel → ScrollView → ColorRect 最小链路）
add_executable(moss
    moss/main.cpp
)
target_link_libraries(moss PRIVATE cosine_app)
target_include_directories(moss PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/moss
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(moss PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(moss shaders copy_assets)

cosine_apply_sanitizers(ui_demo)
cosine_apply_sanitizers(graphics_demo)
cosine_apply_sanitizers(font_lab)
cosine_apply_sanitizers(moss)

# cube：三维旋转立方体
# 后端只有 2D 批管线 所以 3D 变换在 CPU 侧完成（旋转 → 投影 → 背面剔除 → 深度排序）
add_executable(cube
    cube/main.cpp
    cube/cube.cpp
)
target_link_libraries(cube PRIVATE cosine_app)
target_include_directories(cube PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/cube
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(cube PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(cube shaders copy_assets)
cosine_apply_sanitizers(cube)

# city：等距体素小城（正交投影 可切透视）
add_executable(city
    city/main.cpp
    city/city_scene.cpp
)
target_link_libraries(city PRIVATE cosine_app)
target_include_directories(city PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/city
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(city PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(city shaders copy_assets)
cosine_apply_sanitizers(city)

# node_editor：Blender 风格节点编辑器
add_executable(node_editor
    node_editor/main.cpp
    node_editor/graph.cpp
    node_editor/node_canvas.cpp
)
target_link_libraries(node_editor PRIVATE cosine_app)
target_include_directories(node_editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/node_editor
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(node_editor PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(node_editor shaders copy_assets)
cosine_apply_sanitizers(node_editor)

# digit_cnn：手写数字识别（画板 + CPU CNN 前向推理 + 特征图预览）
add_executable(digit_cnn
    digit_cnn/main.cpp
    digit_cnn/digit_canvas.cpp
    digit_cnn/cnn_model.cpp
    digit_cnn/cnn_view.cpp
)
target_link_libraries(digit_cnn PRIVATE cosine_app)
target_include_directories(digit_cnn PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/digit_cnn)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(digit_cnn PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(digit_cnn shaders copy_assets)
cosine_apply_sanitizers(digit_cnn)

# pixel_light_studio：星露谷风格 2D 物理光照与像素编辑工作台（正式地图 + 元素测试场 复用 light2d 管线）
add_executable(pixel_light_studio
    pixel_light_studio/main.cpp
    pixel_light_studio/map_scene.cpp
    pixel_light_studio/studio_scene.cpp
    pixel_light_studio/resource_map.cpp
    pixel_light_studio/world_board.cpp
    pixel_light_studio/shadow_baker.cpp
)
target_link_libraries(pixel_light_studio PRIVATE cosine_app)
target_include_directories(pixel_light_studio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/pixel_light_studio)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(pixel_light_studio PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(pixel_light_studio shaders copy_assets)
cosine_apply_sanitizers(pixel_light_studio)

# primitive_demo：图元展示台（ui_scale 操作面板 + 网格单格选框）
add_executable(primitive_demo
    primitive_demo/main.cpp
)
target_link_libraries(primitive_demo PRIVATE cosine_app)
target_include_directories(primitive_demo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/primitive_demo)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(primitive_demo PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(primitive_demo shaders copy_assets)
cosine_apply_sanitizers(primitive_demo)

# code_editor：直角主题极简 XEL 代码编辑器
add_executable(code_editor
    code_editor/main.cpp
    code_editor/code_view.cpp
    code_editor/text_buffer.cpp
    code_editor/xel_highlighter.cpp
    code_editor/platform_io.cpp
)
target_link_libraries(code_editor PRIVATE cosine_app)
target_include_directories(code_editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/code_editor
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(code_editor PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(code_editor shaders copy_assets)
cosine_apply_sanitizers(code_editor)
if(WIN32)
    target_link_libraries(code_editor PRIVATE comdlg32 user32)
endif()

# ime_lab：TextInput IME preedit/commit 实测入口
add_executable(ime_lab
    ime_lab/main.cpp
)
target_link_libraries(ime_lab PRIVATE cosine_app)
target_include_directories(ime_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ime_lab)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(ime_lab PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(ime_lab shaders copy_assets)
cosine_apply_sanitizers(ime_lab)

# markdown_viewer：直角主题极简 Markdown 阅读器
add_executable(markdown_viewer
    markdown_viewer/main.cpp
    markdown_viewer/markdown.cpp
    markdown_viewer/markdown_view.cpp
)
target_link_libraries(markdown_viewer PRIVATE cosine_app)
target_include_directories(markdown_viewer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/markdown_viewer
    ${STB_INCLUDE_DIR}
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(markdown_viewer PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(markdown_viewer shaders copy_assets)
cosine_apply_sanitizers(markdown_viewer)

# video_demo：确定性动画测试卡 验证离屏捕获与视频导出
add_executable(video_demo
    video_demo/main.cpp
    video_demo/video_scene.cpp
)
target_link_libraries(video_demo PRIVATE cosine_app)
target_include_directories(video_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/video_demo
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(video_demo PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(video_demo shaders copy_assets)
cosine_apply_sanitizers(video_demo)

# interaction_demo：脚本输入 录制/重放 确定性音频与混流验证台
add_executable(interaction_demo
    interaction_demo/main.cpp
)
target_link_libraries(interaction_demo PRIVATE cosine_app)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(interaction_demo PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(interaction_demo shaders copy_assets)
cosine_apply_sanitizers(interaction_demo)

# noise：程序化噪声展示台（GPU 噪声管线 + UI 参数面板）
add_executable(noise
    noise/main.cpp
)
target_link_libraries(noise PRIVATE cosine_app)
target_include_directories(noise PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/noise
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(noise PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(noise shaders copy_assets)
cosine_apply_sanitizers(noise)

# raytrace：光线追踪实验室（GPU 片元着色器解析光追）
add_executable(raytrace
    raytrace/main.cpp
    raytrace/raytrace_scene.cpp
)
target_link_libraries(raytrace PRIVATE cosine_app)
target_include_directories(raytrace PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/raytrace)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(raytrace PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(raytrace shaders copy_assets)
cosine_apply_sanitizers(raytrace)

# lighting：光照实验室（单方向光 + 多光照模型对比）
add_executable(lighting
    lighting/main.cpp
    lighting/lighting_scene.cpp
)
target_link_libraries(lighting PRIVATE cosine_app)
target_include_directories(lighting PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/lighting
    ${CMAKE_CURRENT_SOURCE_DIR}/scene3d
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(lighting PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(lighting shaders copy_assets)
cosine_apply_sanitizers(lighting)

# normals：法线实验室（法线着色 / 法线向量 / 非均匀缩放 / 法线贴图）
add_executable(normals
    normals/main.cpp
    normals/normals_scene.cpp
)
target_link_libraries(normals PRIVATE cosine_app)
target_include_directories(normals PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/normals
    ${CMAKE_CURRENT_SOURCE_DIR}/scene3d
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(normals PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(normals shaders copy_assets)
cosine_apply_sanitizers(normals)

# shading：调试着色演示（法线 / 深度 / uv 可视化）
add_executable(shading
    shading/main.cpp
    shading/shading_scene.cpp
)
target_link_libraries(shading PRIVATE cosine_app)
target_include_directories(shading PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/shading
    ${CMAKE_CURRENT_SOURCE_DIR}/scene3d
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(shading PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(shading shaders copy_assets)
cosine_apply_sanitizers(shading)

# grid：无限网格地面（程序化着色器 + 大四边形 + 距离渐隐）
add_executable(grid
    grid/main.cpp
    grid/grid_scene.cpp
)
target_link_libraries(grid PRIVATE cosine_app)
target_include_directories(grid PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/grid
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(grid PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(grid shaders copy_assets)
cosine_apply_sanitizers(grid)

# scene3d：3D 管线能力展示（程序化体素地形 + 图元 + 投影标签）
add_executable(scene3d
    scene3d/main.cpp
    scene3d/scene.cpp
)
target_link_libraries(scene3d PRIVATE cosine_app)
target_include_directories(scene3d PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/scene3d
)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(scene3d PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(scene3d shaders copy_assets)
cosine_apply_sanitizers(scene3d)

# 多窗口验证（P2）：一个 device 驱动 N 个窗口 各自独立 UI 树
# 存在的意义是目视验证 Window/Renderer/FrameLoop 的 per-window 归属
# 以及 FontAtlasOwner / pipeline 缓存 / VulkanResources 的设备级共享
add_executable(multi_window
    multi_window/main.cpp
)
target_link_libraries(multi_window PRIVATE cosine_app)
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(multi_window PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(multi_window shaders copy_assets)

# dep_graph：仓库级 C/C++ 依赖图与 unused include 分析（纯结构 + clang-tidy）
add_executable(dep_graph
    dep_graph/main.cpp
    dep_graph/demo.cpp
    dep_graph/analysis.cpp
    dep_graph/clang_backend.cpp
    dep_graph/graph_view.cpp
)
target_link_libraries(dep_graph PRIVATE cosine_app Threads::Threads)
target_include_directories(dep_graph PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/dep_graph
)
target_compile_definitions(dep_graph PRIVATE COSINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(dep_graph PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()
add_dependencies(dep_graph shaders copy_assets)
cosine_apply_sanitizers(dep_graph)

# native_window：原生 Win32 窗口 + 自定义标题栏按钮 + DWM 亚克力标题栏
# 独立示例 不包含也不修改 src 代码 只调用 Win32 / DWM / GDI 原生 API
if(WIN32)
    add_executable(native_window WIN32
        native_window/main.cpp
    )
    target_link_libraries(native_window PRIVATE dwmapi user32 gdi32)

    # inject_lab：DLL 注入实验 注入器 + 记事本透明覆盖层 payload
    add_library(inject_payload SHARED
        inject_lab/payload.cpp
    )
    target_include_directories(inject_payload PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/inject_lab)
    target_link_libraries(inject_payload PRIVATE user32 gdi32 dwmapi winmm)
    target_compile_definitions(inject_payload PRIVATE UNICODE _UNICODE)
    set_target_properties(inject_payload PROPERTIES
        PREFIX ""
        OUTPUT_NAME "inject_payload"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
    if(MINGW)
        target_link_options(inject_payload PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_executable(inject_lab
        inject_lab/inject_lab.cpp
    )
    target_include_directories(inject_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/inject_lab)
    target_link_libraries(inject_lab PRIVATE user32 shell32)
    target_compile_definitions(inject_lab PRIVATE UNICODE _UNICODE)
    set_target_properties(inject_lab PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
    add_dependencies(inject_lab inject_payload)

    # pixel_lens：独立 Win32 像素放大镜（WGC + D3D11 + GDI）
    add_executable(pixel_lens
        pixel_lens/main.cpp
    )
    target_link_libraries(pixel_lens PRIVATE
        d3d11 dxgi runtimeobject windowsapp user32 gdi32
    )
    if(MINGW)
        target_link_options(pixel_lens PRIVATE -static-libgcc -static-libstdc++)
    endif()
    set_target_properties(pixel_lens PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )

    # window_control：外部窗口置顶与 DWM 描边颜色控制
    add_executable(window_control WIN32
        window_control/main.cpp
    )
    target_compile_definitions(window_control PRIVATE UNICODE _UNICODE)
    target_link_libraries(window_control PRIVATE user32 gdi32 dwmapi comdlg32)
    set_target_properties(window_control PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )

    # inject_arcade：注入 DLL 把记事本变成文字游戏机
    add_library(inject_arcade_payload SHARED
        inject_arcade/payload.cpp
    )
    target_include_directories(inject_arcade_payload PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/inject_arcade)
    target_link_libraries(inject_arcade_payload PRIVATE user32 gdi32 winmm)
    target_compile_definitions(inject_arcade_payload PRIVATE UNICODE _UNICODE)
    set_target_properties(inject_arcade_payload PROPERTIES
        PREFIX ""
        OUTPUT_NAME "inject_arcade_payload"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
    if(MINGW)
        target_link_options(inject_arcade_payload PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    add_executable(inject_arcade
        inject_arcade/inject_arcade.cpp
    )
    target_include_directories(inject_arcade PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/inject_arcade)
    target_link_libraries(inject_arcade PRIVATE user32 shell32)
    target_compile_definitions(inject_arcade PRIVATE UNICODE _UNICODE)
    set_target_properties(inject_arcade PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )
    add_dependencies(inject_arcade inject_arcade_payload)
endif()
