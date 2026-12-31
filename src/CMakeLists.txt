add_subdirectory(shaders)

# 依赖图（从上到下只用下方的东西）：
#   cosine_core      INTERFACE  core/                 纯值 / 编码工具 零 GPU、零窗口
#   cosine_graphics  INTERFACE  graphics/ 头文件       顶点 / DrawList / 图元描述（零 GPU、零 FreeType）
#   cosine_text      STATIC     graphics/text + FreeType
#   cosine_events    INTERFACE  events/               输入事件与键码
# 目录：graphics/ 只放共享头 图元在 graphics/shapes/ 字体在 graphics/text/

add_library(cosine_core INTERFACE)
target_include_directories(cosine_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(cosine_core INTERFACE glm::glm)

add_library(cosine_graphics INTERFACE)
target_include_directories(cosine_graphics INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(cosine_graphics INTERFACE cosine_core)

find_package(Threads REQUIRED)

add_library(cosine_events INTERFACE)
target_include_directories(cosine_events INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(cosine_events INTERFACE cosine_core)

# 平台服务：文件/进程/中断等 OS 封装 不依赖窗口/GPU 供 model/export/产品层共用
add_library(cosine_services STATIC
    platform/services.cpp
)
target_include_directories(cosine_services PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
if(WIN32)
    target_link_libraries(cosine_services PRIVATE comdlg32 user32 advapi32 shell32)
endif()
if(MSVC)
    target_compile_options(cosine_services PRIVATE /W4)
else()
    target_compile_options(cosine_services PRIVATE -Wall -Wextra -Wshadow)
endif()
cosine_apply_sanitizers(cosine_services)

add_library(cosine_export STATIC
    platform/png_writer.cpp
    export/frame_sink.cpp
    export/raw_sink.cpp
    export/png_sink.cpp
    export/ffmpeg_sink.cpp
    export/ffmpeg_mux.cpp
    export/avi_sink.cpp
    export/mf_sink.cpp
    export/color.cpp
    export/metadata.cpp
    export/video_export.cpp
    export/input_script.cpp
    export/audio.cpp
)
target_include_directories(cosine_export PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(cosine_export PRIVATE ${STB_INCLUDE_DIR})
target_link_libraries(cosine_export PUBLIC
    cosine_graphics
    cosine_events
    cosine_services
    Threads::Threads
)
if(WIN32)
    target_link_libraries(cosine_export PRIVATE mfplat mfreadwrite mfuuid ole32 uuid)
endif()
if(MSVC)
    target_compile_options(cosine_export PRIVATE /W4)
else()
    target_compile_options(cosine_export PRIVATE -Wall -Wextra -Wshadow)
endif()
cosine_apply_sanitizers(cosine_export)

# 字体/文本基础库：只编译一次 供 backend、UI 和测试共同链接
add_library(cosine_text STATIC
    graphics/text/font_atlas.cpp
    graphics/text/font_atlas_builder.cpp
    graphics/text/font_face.cpp
    graphics/text/sdf_atlas.cpp
)
target_include_directories(cosine_text PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(cosine_text PRIVATE ${STB_INCLUDE_DIR})
# 纯 CPU 层：不再向外传播 Vulkan 头 GPU 侧顶点布局描述在
# backend/vulkan/vertex_layout.hpp 只被 cosine_backend 的 renderer 使用
target_link_libraries(cosine_text PUBLIC cosine_graphics freetype)

# 项目模型：场景 / 属性 / 时间轴 / 撤销栈 / 序列化 / 播放
# 只依赖 glm —— 不认识 UI、渲染和后端 因此可以被 UI/编辑器/测试各自使用
# （历史上叫 anim/ 但 2119 行里只有 ~280 行是动画语义 其余是领域模型与持久化 ）
add_library(cosine_model STATIC
    model/easing.cpp
    model/scene.cpp
    model/property.cpp
    model/timeline.cpp
    model/player.cpp
    model/serialize.cpp
    model/resources.cpp
    model/evaluation.cpp
    model/command.cpp
)
target_include_directories(cosine_model PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(cosine_model PUBLIC cosine_core cosine_services)

# UI 库：布局、控件、事件、DrawList 消费端；测试和 ex4 不再各自重复编译
add_library(cosine_ui STATIC
    ui/node.cpp
    ui/debug/pixel_inspector.cpp
    ui/widgets/composites/debug_window.cpp
    ui/widgets/composites/menu_popup.cpp
    ui/widgets/composites/context_menu.cpp
    ui/input/hit_test.cpp
    ui/input/focus_manager.cpp
    ui/input/event_router.cpp
    ui/gesture/gesture.cpp
    ui/scroll/scroll_bar.cpp
    ui/style/theme.cpp
    ui/style/style_state.cpp
    ui/layout/layout_state.cpp
    ui/layout/measure_child.cpp
    ui/system/root.cpp
    ui/system/modal_stack.cpp
    ui/system/ui_system.cpp
    ui/system/ui_runtime.cpp
    ui/widgets/containers/vbox.cpp
    ui/widgets/containers/hbox.cpp
    ui/widgets/containers/linear_layout.cpp
    ui/widgets/containers/grid.cpp
    ui/widgets/containers/wrap.cpp
    ui/widgets/containers/scroll_view.cpp
)
target_include_directories(cosine_ui PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(cosine_ui
    PUBLIC
        cosine_text
        cosine_events
)

# PCH：UI 库的源反复解析标准库、glm 与核心头；先只在库内启用并测量
target_precompile_headers(cosine_ui PRIVATE
    <algorithm>
    <cstdint>
    <format>
    <memory>
    <optional>
    <string>
    <vector>
    <glm/glm.hpp>
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/node.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/style/theme.hpp
)

if(MSVC)
    target_compile_options(cosine_text PRIVATE /W4)
    target_compile_options(cosine_ui PRIVATE /W4)
    target_compile_options(cosine_model PRIVATE /W4)
else()
    target_compile_options(cosine_text PRIVATE -Wall -Wextra -Wshadow)
    target_compile_options(cosine_ui PRIVATE -Wall -Wextra -Wshadow)
    target_compile_options(cosine_model PRIVATE -Wall -Wextra -Wshadow)
endif()

# 把 spv 与 default8.png 嵌成字节数组：文件系统找不到时 read_asset 会兑底
# （安卓上不用另外打包 assets 也能拿到 shader 与字体）
set(COSINE_EMBEDDED_ASSETS_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_assets.cpp")
add_custom_command(
    OUTPUT "${COSINE_EMBEDDED_ASSETS_CPP}"
    COMMAND "${CMAKE_COMMAND}"
            "-DOUT=${COSINE_EMBEDDED_ASSETS_CPP}"
            "-DASSET_BUILD_DIR=${COSINE_ASSET_BUILD_DIR}"
            "-DASSET_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/../assets"
            "-DASSETS=shaders/ui.slang.spv|shaders/scene3d.slang.spv|shaders/grid.slang.spv|shaders/noise.slang.spv|shaders/raytrace.slang.spv|shaders/raytrace_composite.slang.spv|shaders/light2d.slang.spv|fonts/default8.png"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/embed_assets.cmake"
    DEPENDS
        ${COSINE_ASSET_BUILD_DIR}/shaders/ui.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/scene3d.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/grid.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/noise.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/raytrace.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/raytrace_composite.slang.spv
        ${COSINE_ASSET_BUILD_DIR}/shaders/light2d.slang.spv
        ${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts/default8.png
        ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/embed_assets.cmake
    COMMENT "Embedding shaders and default font"
    VERBATIM
)
set_source_files_properties("${COSINE_EMBEDDED_ASSETS_CPP}" PROPERTIES GENERATED TRUE)

# 后端只依赖 Vulkan 与自己的代码 不认识任何窗口库（GLFW 在 cosine_platform_glfw 里）
add_library(cosine_backend STATIC
    platform/asset_path.cpp
    ${COSINE_EMBEDDED_ASSETS_CPP}
    backend/vulkan/vulkan_context.cpp
    backend/vulkan/surface.cpp
    backend/vulkan/swap_chain.cpp
    backend/vulkan/frame_loop.cpp
    backend/vulkan/offscreen_target.cpp
    backend/vulkan/vulkan_resources.cpp
    backend/vulkan/font_atlas_owner.cpp
    backend/vulkan/renderer.cpp
    backend/vulkan/ui_pipeline.cpp
    backend/vulkan/scene3d_pipeline.cpp
    backend/vulkan/pipeline_cache.cpp
    backend/vulkan/image_slots.cpp
)
target_include_directories(cosine_backend PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(cosine_backend SYSTEM PUBLIC
    ${STB_INCLUDE_DIR}
)
target_link_libraries(cosine_backend PUBLIC
    cosine_text
    cosine_events
    Vulkan::Vulkan
)
if(COSINE_VULKAN_INCLUDE_DIR)
    target_include_directories(cosine_backend SYSTEM PUBLIC ${COSINE_VULKAN_INCLUDE_DIR})
endif()
target_compile_definitions(cosine_backend PRIVATE COSINE_ASSET_DIR="${COSINE_ASSET_BUILD_DIR}" COSINE_EMBEDDED_ASSETS)

if(MSVC)
    target_compile_options(cosine_backend PRIVATE /W4)
else()
    target_compile_options(cosine_backend PRIVATE -Wall -Wextra -Wshadow)
endif()

# 只有 Vulkan 头使用 C++ modules（import vulkan_hpp;） 编译器支持扫描时才开启
if(COSINE_CXX_MODULE_SCAN)
    set_target_properties(cosine_backend PROPERTIES CXX_SCAN_FOR_MODULES ON)
endif()

if(COSINE_BUILD_DESKTOP)
    # 桌面平台层：窗口 facade + GLFW 后端 + 可选 Win32 后端 + 系统服务
    add_library(cosine_platform STATIC
        platform/window.cpp
        platform/window_glfw.cpp
    )
    if(WIN32)
        target_sources(cosine_platform PRIVATE platform/window_win32.cpp)
        target_link_libraries(cosine_platform PRIVATE user32 gdi32 advapi32 imm32)
    endif()
    target_include_directories(cosine_platform PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_link_libraries(cosine_platform PUBLIC
        cosine_backend
        cosine_services
        glfw
        Vulkan::Vulkan
    )
    add_library(cosine_platform_glfw ALIAS cosine_platform)
    if(MSVC)
        target_compile_options(cosine_platform PRIVATE /W4)
    else()
        target_compile_options(cosine_platform PRIVATE -Wall -Wextra -Wshadow)
    endif()

    # 应用层：窗口/Vulkan/UI 的装配与事件桥接 供 examples 复用
    add_library(cosine_app STATIC
        xel_application.cpp
    )
    target_include_directories(cosine_app PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${COSINE_GENERATED_DIR}
    )
    target_link_libraries(cosine_app PUBLIC
        cosine_ui
        cosine_platform
        cosine_export
    )
    if(COSINE_CXX_MODULE_SCAN)
        set_target_properties(cosine_app PROPERTIES CXX_SCAN_FOR_MODULES ON)
    endif()
endif()

add_custom_target(copy_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/../assets"
            "${COSINE_ASSET_BUILD_DIR}"
    COMMENT "Copying assets directory"
    VERBATIM
)

# find_package(OpenGl REQUIRED)
# 最终产品（编辑器）默认构建；-DCOSINE_BUILD_EDITOR=OFF 可只构建库与测试
option(COSINE_BUILD_EDITOR "Build the cosine editor executable" ${COSINE_BUILD_DESKTOP})
if(COSINE_BUILD_EDITOR AND COSINE_BUILD_DESKTOP)
    add_subdirectory(cosine)
endif()

cosine_apply_sanitizers(cosine_text)
cosine_apply_sanitizers(cosine_ui)
cosine_apply_sanitizers(cosine_backend)
if(COSINE_BUILD_DESKTOP)
    cosine_apply_sanitizers(cosine_platform)
    cosine_apply_sanitizers(cosine_app)
endif()
