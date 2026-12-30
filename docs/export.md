# 导出后端与产品化

## 编码后端

`FrameSink` 统一接收 RGBA8Srgb `FrameBuffer`，`EncoderBackend` 可切换：

| 后端 | 说明 |
|---|---|
| `Raw` | RGBA/BGRA 原始帧 + JSON 元数据 |
| `PngSequence` | 逐帧 PNG，支持断点续渲 |
| `Ffmpeg` | 外部 ffmpeg 管道编码 H.264/H.265/VP9 |
| `Builtin` | 内置未压缩 AVI（RIFF AVI + BGR24），无外部依赖 |
| `MediaFoundation` | Windows `IMFSinkWriter` H.264/HEVC（不依赖 ffmpeg） |

`EncoderBackend::Auto` 规则：

- `.raw` 直接走 Raw
- 找到 ffmpeg 时走 Ffmpeg
- Windows 且 `ffmpeg_path` 为空、输出 `.mp4/.mov`、编码 H.264/HEVC 时走 Media Foundation
- 否则按 `FallbackSink` 回退 Raw 或 PNG 序列

环境变量：`COSINE_EXPORT_BACKEND=auto|raw|png|ffmpeg|builtin|mf`。

## Media Foundation 与硬件路径

`MediaFoundationSink`（`src/export/mf_sink.cpp`）：

- 输入 RGBA 在 CPU 转为 NV12，支持 BT.601/709/2020 与 limited/full range
- 输出 H.264/HEVC 到 `.mp4/.mov`
- 通过 `MFCreateSinkWriterFromURL` 创建 writer，`AddStream` / `SetInputMediaType` / `WriteSample` / `Finalize`
- 失败/取消清理半成品；奇数尺寸、VP9 在 open 阶段拒绝
- 设置 `MF_SINK_WRITER_DISABLE_THROTTLING`；请求硬件时设置 `MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS`
- 音频仍由导出会话生成 PCM/WAV；ffmpeg 可用时走 mux，否则保留视频 + 独立音频 sidecar

硬件编码（FFmpeg 路径）：

| 配置 | 编码器映射 |
|---|---|
| `nvenc` | `h264_nvenc` / `hevc_nvenc` |
| `amf` | `h264_amf` / `hevc_amf` |
| `qsv` | `h264_qsv` / `hevc_qsv` / `vp9_qsv` |
| `videotoolbox` | `h264_videotoolbox` / `hevc_videotoolbox` |

环境变量：`COSINE_EXPORT_HARDWARE=none|auto|nvenc|amf|qsv|videotoolbox`、`COSINE_EXPORT_HARDWARE_FALLBACK=0|1`。`auto` 探测 ffmpeg 已编译编码器并按平台优先选择；不可用时根据 fallback 回退软件编码。实际可编码能力仍取决于驱动与编码器运行时。

## 色彩管理

`ColorConfig`（`src/export/color.hpp`）：

- `matrix`: `bt601/bt709/bt2020`
- `range`: `limited(tv)` / `full(pc)`
- `primaries`: `bt709/bt2020/displayp3`
- `transfer`: `bt709/srgb/linear/pq/hlg`
- `alpha`: `preserve/composite/opaque`
- `background`: sRGB 背景色，默认黑色

行为：

- `apply_alpha_mode` 按预乘 alpha 合成背景或保留/丢弃 alpha；非 alpha Sink 默认合成
- `rgba_to_nv12` / `rgba_to_bgr24` 完成矩阵、范围、alpha/背景填充与色度下采样（2x2）
- FFmpeg 参数传递 `-colorspace/-color_primaries/-color_trc/-color_range`；x264/x265 同步写入码流 VUI 参数
- 环境变量：`COSINE_EXPORT_COLOR_MATRIX/RANGE/PRIMARIES/TRANSFER`、`COSINE_EXPORT_ALPHA`、`COSINE_EXPORT_BACKGROUND=#RRGGBB[AA]`

当前范围：8-bit SDR 像素转换完整；HDR/线性已完成配置、校验、元数据/码流标签与接口，10-bit HDR 源、色调映射和 PQ/HLG 实际编码留待后续阶段。

## 容器元数据

`ContainerMetadata`（`src/export/metadata.hpp`）：

- `title`、`comment`、`timecode`、`video_language`
- `chapters`：`Chapter { start_seconds, end_seconds, title }`；FFmpeg 路径写 `ffmetadata` 临时文件并通过 `-map_chapters` 注入
- `subtitles`：`SubtitleTrack { path, language, title, closed_caption }`；FFmpeg mux 路径支持 `.srt/.ass/.vtt` 输入映射与流 metadata，MP4/MOV 转 `mov_text`；WebM 暂不支持字幕
- MP4/MOV 时间码使用 `-timecode` 写入时间码轨，其他容器保留 `-metadata timecode=...`
- AVI 写入 `LIST INFO` 的 `INAM/ICMT`；Media Foundation 路径当前不写入章节/字幕 metadata

环境变量：`COSINE_EXPORT_METADATA_TITLE/COMMENT/TIMECODE/LANGUAGE`。

## 进度、取消、分段、续渲、重试

- 进度：`VideoExportConfig::progress` 回调 `ExportProgress { stage, frames_total/completed/written, resumed_frames, attempt/attempts, elapsed_seconds, fraction() }`；阶段 `Rendering/Encoding/Finalizing/Completed`
- 取消：全局 `request_export_cancel()` / Ctrl+C，或每任务 `CancelToken` + `cancel_export()`
- 分段：`VideoExportConfig::start_frame` 偏移时间轴；`spec.frame_count` 为本次段帧数，音频按绝对采样区间裁剪写入；`COSINE_EXPORT_START_FRAME`
- 断点续渲：`PngSequenceOptions::resume` / `VideoExportConfig::resume` 扫描连续已有 `_NNNN.png`，跳过已渲染帧的捕获但继续推进 update 时间轴，只追加剩余帧；取消/失败只清理本次新写帧；`COSINE_EXPORT_RESUME=1`
- 重试：`VideoExportConfig::max_attempts`（1..8）对失败尝试重跑，取消/无效配置不重试；`COSINE_EXPORT_ATTEMPTS`；`Application::set_export_sink_factory` 可注入自定义后端/测试故障

## 专业中间格式评估

| 格式 | 优点 | 成本/限制 | 结论 |
|---|---|---|---|
| PNG 序列 | 无损 8-bit sRGB/alpha、可断点续渲、可断点验收、无外部依赖 | 无线性/HDR 浮点、体积大、逐帧文件多 | 当前默认中间/调试格式，已实现续渲 |
| EXR 序列 | 线性/HDR 浮点、半浮/全浮、多通道、合成/调色专业流程 | 需引入 OpenEXR/Imath/zlib 等依赖，IO 与内存成本高，需要场景线性色彩管线 | 当前不引入依赖；待真实 HDR/合成需求出现后新增可选 `ExrSequenceSink`，不替换 PNG |

## 大分辨率性能基准

工具：`tools/export_bench/main.cpp`（`build/tools/export_bench.exe`）

```bash
./build/tools/export_bench --width 3840 --height 2160 --fps 60 --seconds 60 --frames 6 --queue 4 --mode convert
./build/tools/export_bench --width 3840 --height 2160 --fps 60 --frames 2 --mode avi --output build/bench_4k
./build/tools/export_bench --width 3840 --height 2160 --fps 60 --frames 2 --mode ffmpeg --output build/bench_4k
```

本机（NVIDIA RTX 4060 Laptop，Release `-O3`）4K 基准记录：

- 单帧内存：RGBA 31.64 MiB、NV12 11.87 MiB、BGR24 23.73 MiB
- 4 帧 RGBA 队列约 126.56 MiB；60 秒双声道 48k PCM 约 10.99 MiB
- 60 秒 60fps = 3600 帧；长时长内存主要随队列深度与当前帧转换缓冲线性增长，不会按总帧数缓存
- CPU 标量 RGBA→NV12 约 5.4~5.7 fps（170~180 MiB/s 输入）；RGBA→BGR24 约 6.5~6.7 fps（204~211 MiB/s 输入）
- 内置 AVI Sink（4K，2 帧）约 3.9 fps / 123 MiB/s 输入；FFmpeg 管道（4K，2 帧）约 8.5 fps / 269 MiB/s 输入

结论：4K60 实时离屏导出当前瓶颈在 CPU 帧格式转换与标量色彩路径；产品化下一步应优先引入 GPU 转换/直接捕获无 alpha 帧并降低队列拷贝。写入与队列内存边界可控。

## 第三方编解码许可与分发策略

- 仓库不捆绑第三方编解码二进制；FFmpeg 是可选外部可执行文件，通过 PATH 或 `COSINE_FFMPEG` 查找
- FFmpeg 的许可取决于具体构建：LGPL 基础构建、启用 libx264/libx265 后通常受 GPL 约束；libvpx、libopus 为 BSD 风格许可；硬件编码器还受 NVIDIA/AMD/Intel/Apple SDK 与驱动条款约束
- 默认建议分发：不随产品分发 GPL FFmpeg 构建；需要 GPL 编码器时由用户自行安装/自行合规；产品自带内置 AVI 与 Windows Media Foundation 路径（系统组件）不依赖 FFmpeg
- 内置 AVI、PNG 写出、Media Foundation 调用不引入新的第三方编解码许可；`stb_image_write` 维持项目既有依赖许可
- `MediaFoundationSink` 与内置 AVI Sink 为默认安全路径；FFmpeg 编码器作为可选能力显式提示

## 验证

- `test_export_phase4`：色域/范围/alpha/背景、NV12/BGR24、元数据/章节/字幕参数、AVI、PNG 续渲、Media Foundation 直连、FFmpeg 元数据真实编码、后端工厂
- `test_export_session`：进度、取消 token、分段起始帧与音频采样偏移、PNG 应用续渲、重试与 Media Foundation 应用导出
- `test_export_e2e_phaseB`：AVI + 音频 sidecar、MP4/MOV ffmpeg 音视频混流、无 ffmpeg 时 Auto 回退 Media Foundation
- `test_editor_phaseB`：编辑器内 Raw + 音频 sidecar、ffmpeg 混流与临时文件清理
- `test_video_export` / `test_audio_export` 回归

编辑器导出窗口（`ExportDialog`）提供输出路径、宽高/FPS/时长/帧数、Backend/Codec/CRF/Bitrate/Preset、Hardware 与 fallback、FFmpeg 可选路径、音频开关/格式/采样率/声道/码率、色彩矩阵/范围/Primaries/Transfer/Alpha/背景、标题/注释/时间码/语言、Start frame/Resume 与 Export/Cancel/Retry/Open Output。导出会话在 ffmpeg 可用时把音频与视频混流，失败/取消时清理临时视频与音频。
