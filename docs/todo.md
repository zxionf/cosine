# TODO

## 架构原则

- 分层：examples/编辑器宿主 → cosine（文档/场景/视图/动画）→ ui → graphics → backend/vulkan → platform；export 只依赖 graphics 离屏捕获与通用帧接口
- 上层不直接依赖 Vulkan 细节；backend 保持可替换边界
- CPU 负责布局、物理像素策略、时间求值、顶点提交；GPU 负责 Crisp 二值覆盖与 Smooth AA
- 公共图形 API 保持直觉几何命名，不为旧 API 留兼容层
- 示例与独立 Win32 实验留在 `examples/`，不进入 `src` 依赖图
- 导出与交互渲染共用渲染图，不单独写第二套绘制逻辑；文件删除先确认，测试与快照随行为同步更新

## 当前主线：产品化路线（半成品 → 可交付 v1）

定位：面向 2D 场景与动效的桌面创作工具，提供实时预览 + 确定性 PNG/视频/音频导出。不扩成通用 3D 引擎、完整 IDE 或系统工具合集。

### 阶段 A：可用编辑器 MVP

目标：独立完成 新建项目 → 导入素材 → 摆场景 → 做动画 → 保存 → 重开 → 导出视频。

- [x] 画布直接操作：选中框拖动/缩放/旋转、网格/像素吸附、框选与多选
- [x] 节点编辑操作：复制/粘贴/复制节点、层级调整、z/layer、锁定/隐藏、删除；全部走 `Document::Transaction`
- [x] 时间轴编辑补全：关键帧多选/批量移动/删除/复制粘贴、缓动查看与编辑、轨道添加删除、折叠分组
- [x] 播放与时间轴体验：播放/暂停/循环/拖动/步进帧稳定同步预览、属性面板和时间轴
- [x] 编辑器内导出 UI：输出路径、尺寸、fps、时长/帧数、编码后端、硬件编码与回退、音频、色彩、背景、元数据
- [x] 导出进度/取消/失败原因/重试/续渲提示；完成后可定位输出文件
- [x] 导出配置复用 `cosine_export`，不要把产品操作只留在 `COSINE_EXPORT_*` 环境变量
- [x] 项目生命周期 UI：新建模板、画布尺寸/背景/导出设置、资源导入/替换/缺失修复、恢复提示、关闭未保存提示

### 阶段 B：可发布

- [x] 文本最低产品线：可靠的中英文/CJK 字体回退链，字体加载失败明确提示
- [x] 真实工作流 E2E：新建→加节点→改属性→打关键帧→拖关键帧→undo/redo→保存→重开→恢复→导出
- [x] 导出 E2E：MP4/MOV/AVI、带音频、进度取消、断点续渲、MediaFoundation/FFmpeg 回退
- [x] Windows 打包与发布冒烟：启动、字体、资源路径、配置目录、设置恢复
- [x] 性能预算：目标机器 60fps 预览；导出吞吐基准回归；避免鼠标悬停/布局抖动
- [x] 环境变量仅保留自动化/诊断入口；常规操作全部由 UI 完成

### 阶段 C：差异化与边界收口

- [ ] `pixel_light_studio` 定位收口：作为 cosine 旗舰示例/垂直模板复用主文档与导出，或独立产品化；不再双线并行膨胀
- [ ] XEL 新语法未定稿前冻结解释器重写；v1.0 不依赖 XEL
- [ ] 决定窗口后端主次：Windows-first 以 Win32 为主/GLFW 为后备，或跨平台以 GLFW 为主
- [ ] `code_editor` / `markdown_viewer` 明确为示例与回归场，不进入 cosine 主产品菜单
- [ ] `native_window` / `window_control` / `inject_lab` / `inject_arcade` / `pixel_lens` 保持为独立实验，不纳入主线发布
- [ ] 3D/raytrace/noise/lighting 示例不作为产品发布阻塞项

### 暂缓之后

- [ ] 复杂文本 shaping / BiDi / `TextSpan` / emoji 彩色字体
- [ ] MSDF 字体、10-bit HDR/EXR、插件系统、docking、多文档标签、无障碍
- [ ] R15 剩余 shaping、G1 圆角嵌套裁剪、G2 字体 MSDF、G3 SVG 图标评估、Smooth polyline overdraw
- [ ] 平台高级能力：托盘/原生菜单、多显示器 DPI、触控/笔、拖放文件

## 引擎剩余待办

### Graphics / 文本（阶段 0 未完成项）

- [ ] 完成 `R15` 文本 shaping（BiDi / 复杂字形 / 字体回退；IME 已做）
- [ ] 完成 `G1` 圆角嵌套裁剪（子项/图片/阴影不再被矩形 scissor 切直角）
- [ ] 完成 `G2` 字体 MSDF 路线（按 `docs/todo-fntmsdf.md` P0–P3）
- [ ] 完成 `G3` 图标清单与 SVG 输入评估
- [ ] 清理 Smooth 折线半透明 overdraw 与批次状态边界（Graphics 批次 6）
- [ ] 清理历史告警：`renderer.cpp` `waitForFences` nodiscard 未使用返回值

### 文本与字体回退（5.4 剩余）

- [ ] `TextSpan` 富文本评估（真实需求出现时）
- [x] 字体回退链基础（阶段 B）：多候选字体列表 + 按 codepoint 尝试 loader 链；Windows/Unix 系统字体目录扫描；`COSINE_CJK_FONT_FACE` 独立生效；缺字在全部字体失败后缓存并在新增字体时失效；找不到可用字体时状态栏 + 启动对话框明确提示
- [ ] 字体回退链进阶（5.4 剩余）：
  - 缺口：无 family/weight/italic 匹配与按 run 选字；无 emoji/彩色字体；无图集淘汰/分页
  - 缺口：`default8.png` 仅 256 个 ASCII 位图格且无动态 glyph loader
  - 缺口：无 DirectWrite/CoreText/fontconfig 字体矩阵与系统字体枚举 API

### 平台细节收口（model/cosine 不直接依赖 windows.h）

- [ ] 原子文件替换移入 platform：`src/model/serialize.cpp`、`src/cosine/document/autosave.cpp` 当前在 `_WIN32` 下直接 `#include <windows.h>` 调 `MoveFileExA`
- [ ] 打开输出路径移入 platform：`src/cosine/app/editor.cpp` 当前在 `_WIN32` 下直接 `#include <windows.h>` 调 `ShellExecuteA`
- [ ] 清理后依赖图验收：model / cosine 不再直接依赖 `windows.h`；export 里的平台相关代码（`ffmpeg_sink.cpp` / `ffmpeg_mux.cpp` / `video_export.cpp`）按需评估是否一并迁入 platform 服务

### XEL

- [ ] XEL 新语法定稿后收敛正式 BNF 并重写解释器

## 暂停池

| 项 | 挂起原因 | 重启条件 |
|---|---|---|
| 亚像素策略 | 需与 pixel_snap 做矩阵实验 | 有实测数据后 |
| TextSpan 文本片段 | 无富文本需求 | 编辑器行内多色 |
| SDF / MSDF | 圆角与图标已走 SDF；字体仍逐字号栅格化 | 超大字号 / 描边字体 |
| 缓动曲线可配置 | 四档够用 | 动画需求复杂 |
| SceneView rotation 单测 | 靠截图人工验收 | 旋转逻辑再改时 |

### 验收与基线

- [x] 每次架构改动保持全量 ctest 通过
- [x] 图形/UI 行为变化同步重录对应 snapshot 基线（Zed-like 视觉升级后已重录 ui_style_snapshot / ui_render_snapshot）
- [x] 导出链路验证帧数、时间、尺寸、颜色格式、字体和恢复状态一致
- [x] 示例冒烟无 Vulkan validation error
- [x] 构建命令保持 `-j4`，不引入 Python/Node 依赖

## UI 视觉升级（Zed-like 风格）

目标：借鉴 Zed 视觉美学提升默认主题与控件观感，不做功能/布局升级；常规操作不变。

- 色调：默认中性灰黑，强调色使用低饱和蓝；降低语义色饱和度；选中/悬停用轻微叠色而非高饱和实块
- 圆角：docked 面板默认直角 `radius_panel=0`；card/row 4；控件 4；浮层/窗口/tooltip 6；仅 pill 保持胶囊
- 密度：默认 body 13 / small 11 / heading 15 / control_height 26 / row_height 24；保留三档 density
- 删除 `rounded_style` 设置：移除字段、设置持久化、Settings 下拉、`COSINE_EDITOR_ROUNDED` 诊断覆盖与相关测试/文档引用
- Panel / ScrollPanel / Splitter：Flush 贴边表面默认无圆角无边框无外围 padding；1px hairline splitter + 较宽透明 hit 区；Card/Elevated/Window 与浮层保留圆角
- 控件：Button/Input/Dropdown/Checkbox/Tab/Menu/ScrollBar/Tooltip/Window 收敛边框、高度、状态叠色与 1px focus
- 文档与验收：更新 `docs/ui_theme_tokens.md` / `docs/ci.md`；重录 UI snapshots；全量 ctest 与示例冒烟通过
- 实施进度（按顺序）：
  - [x] 主题令牌、中性灰黑+低饱和蓝、字号/密度/圆角默认值
  - [x] 删除 `rounded_style` 设置及相关持久化/UI/环境变量/测试
  - [x] Panel / ScrollPanel Flush 贴边规则、Dialog/Card/Overlay padding 显式化
  - [x] Splitter 1px 视觉线 + ScrollBar/Tooltip/Menu/Dropdown/Window 浮层圆角与边框规则
  - [x] 控件密度与状态收敛（Button/Input/Checkbox/Tab/Menu/Window chrome）
  - [x] 文档更新、snapshot 重录、全量测试与示例冒烟
