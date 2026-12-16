# 把资源文件嵌成 C++ 字节数组（实现 platform/embedded_assets.hpp）
#
# 入参：
#   OUT              输出 .cpp
#   ASSET_BUILD_DIR  构建期生成资源目录（shaders/*.spv 在这里）
#   ASSET_SOURCE_DIR 仓库的 assets/ 目录（字体等）
#   ASSETS           竖线分隔的相对路径列表 例如 "shaders/ui.slang.spv|fonts/default8.png"
string(REPLACE "|" ";" asset_list "${ASSETS}")

set(body "")
set(entries "")
set(index 0)
foreach(name IN LISTS asset_list)
    if(EXISTS "${ASSET_BUILD_DIR}/${name}")
        set(path "${ASSET_BUILD_DIR}/${name}")
    else()
        set(path "${ASSET_SOURCE_DIR}/${name}")
    endif()
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "embed_assets: missing ${path}")
    endif()

    file(READ "${path}" hex HEX)
    string(LENGTH "${hex}" hex_length)
    math(EXPR byte_count "${hex_length} / 2")
    # 每字节 0xAB, 每 16 字节换行（CMake 的 regex 不支持 {16} 量词 只能写开）
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    string(REGEX REPLACE
        "((0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,)(0x..,))"
        "\\1
" hex "${hex}")

    string(APPEND body "const unsigned char kAsset${index}[] = {\n${hex}\n};\n\n")
    string(APPEND entries "    {\"${name}\", reinterpret_cast<const char*>(kAsset${index}), ${byte_count}},\n")
    math(EXPR index "${index} + 1")
endforeach()

file(WRITE "${OUT}"
"// 由 cmake/embed_assets.cmake 生成 不要手改
#include \"platform/embedded_assets.hpp\"

namespace xel::backend::detail
{
namespace
{
${body}} // namespace

const EmbeddedAsset* embedded_assets(std::size_t& count)
{
    static const EmbeddedAsset kAssets[] = {
${entries}    };
    count = sizeof(kAssets) / sizeof(kAssets[0]);
    return kAssets;
}
} // namespace xel::backend::detail
")
