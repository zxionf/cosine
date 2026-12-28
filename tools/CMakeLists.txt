# 开发期工具（不参与运行时、不进打包）
#
# mtsdf_gen：把内置几何烘焙成 MTSDF 图标图集（PNG + JSON）
# 生成物提交在 assets/sdf/ 下 构建时不需要再跑它
add_executable(mtsdf_gen mtsdf_gen/main.cpp)
target_link_libraries(mtsdf_gen PRIVATE msdfgen-core)
target_include_directories(mtsdf_gen PRIVATE ${STB_INCLUDE_DIR})

# cnn_train：训练 digit_cnn demo 的 MNIST 权重（纯 C++ 开发期工具 不链接运行时）
add_executable(cnn_train cnn_train/main.cpp)

# stardew_import：解析 xnbcli 解包后的 xTile TBIN 地图并烘焙 demo 用世界纹理
add_executable(stardew_import stardew_import/main.cpp)
target_include_directories(stardew_import PRIVATE ${STB_INCLUDE_DIR})

# export_bench：导出链路大分辨率/长时长内存与吞吐基准
add_executable(export_bench export_bench/main.cpp)
target_link_libraries(export_bench PRIVATE cosine_export)
