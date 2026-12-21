#pragma once

#include "pipeline_desc.hpp"

namespace xel::backend::vulkan
{
// 3D 管线规格：深度测试 + 背面剔除 + 逐物体推送常量
//
// 与 ui 管线共用描述符布局（binding 0 = 相机 UBO，binding 1 = 纹理）
// 共享方式见 Renderer::create_descriptor_sets —— 3D 直接复用 UI 的描述符集
PipelineDesc scene3d_pipeline_desc();

// 线框：line-list 拓扑、不剔面、不写深度（线不应该遮挡后面的几何）
// 着色器与实体面共用 靠 push constant 的 ShadeMode::Unlit 关闭光照
// line_width > 1 需要 wideLines 特性
PipelineDesc scene3d_line_pipeline_desc(float line_width = 1.0f);

// 无限网格：程序化着色器 + 大四边形
// 不剔面（四边形从上看是逆时针 但相机可能在地面下方） 深度写开以便正确遮挡
PipelineDesc grid_pipeline_desc();

// 程序化噪声：屏幕空间 quad + noise.slang
// 不测深度也不写深度（2D 覆盖层 画在 3D 之后） 矩形位置由 NoisePush 给
PipelineDesc noise_pipeline_desc();

// 光线追踪：屏幕空间 quad + raytrace.slang
// 不测深度也不写深度 矩形与相机基向量由 RaytracePush 给
PipelineDesc raytrace_pipeline_desc();

// 光追累积结果合成：采样 binding 2 的累积纹理 画到主目标
PipelineDesc raytrace_composite_pipeline_desc();

// 2D 物理光照：屏幕空间 quad + light2d.slang
PipelineDesc light2d_pipeline_desc();
} // namespace xel::backend::vulkan
