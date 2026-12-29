cmake_minimum_required(VERSION 4.0.0)
project(cosine VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)

find_package(Threads REQUIRED)

# 可选编译器缓存：环境里装了 ccache 就自动启用 未安装时行为不变
find_program(COSINE_CCACHE ccache)
if(COSINE_CCACHE)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${COSINE_CCACHE}")
    set(CMAKE_C_COMPILER_LAUNCHER "${COSINE_CCACHE}")
    message(STATUS "cosine: using ccache ${COSINE_CCACHE}")
    # ccache 与 PCH 组合时 clean 后 PCH 文件重建会让大量对象缓存失效；
    # 实测有 PCH 的热缓存 clean 21.8s 无 PCH 15.4s 默认让 ccache 优先
    if(NOT DEFINED CMAKE_DISABLE_PRECOMPILE_HEADERS)
        set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
    endif()
endif()
set(COSINE_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated" CACHE INTERNAL "Generated headers")
file(MAKE_DIRECTORY "${COSINE_GENERATED_DIR}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp.in"
               "${COSINE_GENERATED_DIR}/xel/version.hpp" @ONLY)
# 项目只在 Vulkan 头（import vulkan_hpp;）使用 C++ modules
# 默认关闭全局 module scan 避免普通测试/图形目标被 -fmodules-ts 和 CXX_SCAN 额外消耗内存；
# 需要 modules 的 target 在 src/CMakeLists.txt 里单独打开 CXX_SCAN_FOR_MODULES
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# 只有编译器提供 import graph 依赖扫描时才打开 CXX_SCAN_FOR_MODULES
# 否则 CMake 生成阶段会直接报错（例如 Ubuntu 24.04 的 GCC 13）
# 已知支持：GCC >= 14、Clang >= 16、MSVC >= 19.34（VS 17.4）
set(COSINE_CXX_MODULE_SCAN OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
    set(COSINE_CXX_MODULE_SCAN ON)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16)
    set(COSINE_CXX_MODULE_SCAN ON)
elseif(MSVC AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 19.34)
    set(COSINE_CXX_MODULE_SCAN ON)
endif()
message(STATUS "cosine: C++ module scan ${COSINE_CXX_MODULE_SCAN}")
include(FetchContent)

# 分层开关：桌面壳（GLFW + Application）与其上的示例/编辑器/测试默认在非安卓上开启
# 其它平台（安卓等）只引用无窗口的后端库：-DCOSINE_BUILD_DESKTOP=OFF
if(ANDROID)
    set(_cosine_desktop_default OFF)
else()
    set(_cosine_desktop_default ON)
endif()
option(COSINE_BUILD_DESKTOP "构建 GLFW 桌面壳（Application / 示例 / 编辑器 / 测试）" ${_cosine_desktop_default})
option(COSINE_BUILD_EXAMPLES "构建 examples/" ${COSINE_BUILD_DESKTOP})
option(COSINE_BUILD_TESTS "构建 test/ 与 CTest" ${COSINE_BUILD_DESKTOP})
option(COSINE_BUILD_TOOLS "构建 tools/（开发期离线工具）" ${COSINE_BUILD_DESKTOP})
option(COSINE_BUILD_INTERPRETER "构建 interpreter/" ${COSINE_BUILD_DESKTOP})
set(COSINE_VULKAN_INCLUDE_DIR "" CACHE PATH "额外的 Vulkan 头目录（NDK 自带头缺 vulkan_raii.hpp 时指向 Vulkan-Headers）")
if(ANDROID AND NOT COSINE_VULKAN_INCLUDE_DIR AND DEFINED ENV{VULKAN_SDK})
    # 安卓交叉构建：NDK 只有 C 头 用宿主 Vulkan SDK 的头补 vulkan_raii.hpp
    if(EXISTS "$ENV{VULKAN_SDK}/include/vulkan/vulkan_raii.hpp")
        set(COSINE_VULKAN_INCLUDE_DIR "$ENV{VULKAN_SDK}/include")
    endif()
endif()
if(COSINE_VULKAN_INCLUDE_DIR)
    include_directories(SYSTEM ${COSINE_VULKAN_INCLUDE_DIR})
endif()

# find_package(glm CONFIG REQUIRED)
if(NOT TARGET Vulkan::Vulkan)
    if(ANDROID)
        # NDK 的 sysroot 自带 libvulkan 存根与 Vulkan 头 不要用宿主 SDK 的库
        add_library(Vulkan::Vulkan INTERFACE IMPORTED)
        target_link_libraries(Vulkan::Vulkan INTERFACE vulkan)
    else()
        find_package(Vulkan REQUIRED)
    endif()
endif()

if(COSINE_BUILD_TESTS)
    enable_testing()
endif()

set(COSINE_ASSET_BUILD_DIR "${CMAKE_BINARY_DIR}/src/assets" CACHE INTERNAL "Runtime asset directory")

option(COSINE_GLFW_WAYLAND "Build GLFW with Wayland support" ON)
option(COSINE_GLFW_X11 "Build GLFW with X11 support" OFF)

# 可选 sanitizer（address/undefined/thread） 只作用于自有 target 不污染第三方依赖
set(COSINE_SANITIZE "" CACHE STRING "Sanitizers for project targets: address;undefined;thread")
set_property(CACHE COSINE_SANITIZE PROPERTY STRINGS "" address undefined thread)

function(cosine_apply_sanitizers target)
    if(NOT COSINE_SANITIZE)
        return()
    endif()
    foreach(sanitizer IN LISTS COSINE_SANITIZE)
        if(NOT sanitizer MATCHES "^(address|undefined|thread|leak)$")
            message(FATAL_ERROR "Unsupported sanitizer: ${sanitizer}")
        endif()
    endforeach()
    set(flags -fsanitize=${COSINE_SANITIZE} -fno-omit-frame-pointer -g)
    target_compile_options(${target} PUBLIC ${flags})
    target_link_options(${target} PUBLIC ${flags})
endfunction()

# 配置 GLFW 编译选项（避免编译示例和测试）
if(COSINE_BUILD_DESKTOP)
    if(NOT COSINE_GLFW_WAYLAND AND NOT COSINE_GLFW_X11)
        message(FATAL_ERROR "At least one of COSINE_GLFW_WAYLAND / COSINE_GLFW_X11 must be ON")
    endif()
    set(GLFW_BUILD_WAYLAND ${COSINE_GLFW_WAYLAND} CACHE BOOL "" FORCE)
    set(GLFW_BUILD_X11 ${COSINE_GLFW_X11} CACHE BOOL "" FORCE)
    set(GLFW_USE_EGL ${COSINE_GLFW_WAYLAND} CACHE BOOL "" FORCE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

    # 声明 FetchContent
    FetchContent_Declare(
        glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4
        GIT_SHALLOW TRUE
    )
    # 获取 GLFW
    FetchContent_MakeAvailable(glfw)

    # 项目只使用 Vulkan 不使用 OpenGL：让所有包含 GLFW 头的目标都阻止 glfw3.h 拉入
    # <GL/gl.h> 等客户端 API 头 否则缺少 GL 开发包的机器（如 CI）会编译失败
    target_compile_definitions(glfw INTERFACE GLFW_INCLUDE_NONE)
endif()

set(FT_DISABLE_ZLIB       TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2      TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG        TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ   TRUE CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI     TRUE CACHE BOOL "" FORCE)
FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-13-3
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(freetype)

# stb 是单头库 用固定 commit 注意：**不能**同时给 GIT_SHALLOW TRUE
# 因为浅克隆拿不到任意提交（FetchContent 会报 "Failed to checkout tag"）
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5
)
FetchContent_MakeAvailable(stb)
set(STB_INCLUDE_DIR ${stb_SOURCE_DIR} CACHE INTERNAL "stb include dir")

FetchContent_Declare(
  glm
  GIT_REPOSITORY https://github.com/g-truc/glm.git
  GIT_TAG 1.0.1
)
FetchContent_MakeAvailable(glm)

# MTSDF 距离场生成（只取 core：不需要 freetype/libpng 扩展）
# 用于 tools/mtsdf_gen 生成图标图集；运行时与测试都不依赖它
if(COSINE_BUILD_TOOLS)
    set(MSDFGEN_CORE_ONLY ON CACHE BOOL "" FORCE)
    set(MSDFGEN_BUILD_STANDALONE OFF CACHE BOOL "" FORCE)
    set(MSDFGEN_USE_VCPKG OFF CACHE BOOL "" FORCE)
    set(MSDFGEN_USE_SKIA OFF CACHE BOOL "" FORCE)
    set(MSDFGEN_USE_CPP11 OFF CACHE BOOL "" FORCE)
    set(MSDFGEN_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        msdfgen
        GIT_REPOSITORY https://github.com/Chlumsky/msdfgen.git
        GIT_TAG v1.12
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(msdfgen)
endif()

add_subdirectory(src)
if(COSINE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(COSINE_BUILD_TESTS)
    add_subdirectory(test)
endif()
if(COSINE_BUILD_INTERPRETER)
    add_subdirectory(interpreter)
endif()
if(COSINE_BUILD_TOOLS)
    add_subdirectory(tools)
endif()
