# TODO

## 欠账（R / D 编号）

| 编号 | 内容 | 归属 |
|---|---|---|
| R15 | 文本 shaping：BiDi / 复杂字形 / 字体回退 / IME | ui |
| R17 | 序列化：二进制格式已定，资源引用待 CO-2 | cosine |
| D01 | 圆角抗锯齿：解析 SDF 已覆盖圆角/胶囊/边框/内阴影；图标走 MTSDF 图集。| ui |
| D03 | SceneView 椭圆/文字不随 rotation 旋转 | model/ui |
| D07 | 无自动保存 / 崩溃恢复 | cosine |
| D08 | 属性面板不显示动画求值结果 | cosine |

## 暂停池

| 项 | 挂起原因 | 重启条件 |
|---|---|---|
| 亚像素策略 | 需与 pixel_snap 做矩阵实验 | 有实测数据后 |
| TextSpan 文本片段 | 无富文本需求 | 编辑器行内多色 |
| SDF / MSDF | 圆角与图标已走 SDF；字体仍逐字号栅格化 | 超大字号 / 描边字体 |
| IME preedit | 无中文输入实测 | 真实输入法场景 |
| 缓动曲线可配置 | 四档够用 | 动画需求复杂 |
| SceneView rotation 单测 | 靠截图人工验收 | 旋转逻辑再改时 |

## 图形 / 字体

| 编号 | 内容 | 归属 | 成本 |
|---|---|---|---|
| G1 | 圆角**裁剪**（`push_clip` 仍是矩形 scissor） | ui | 中 |
| G2 | 字体 MSDF（方案见 `docs/todo-fntmsdf.md`，P0–P3） | graphics | 大 |
| G3 | 图标清单扩充 / SVG 输入（现在 8 个内置几何） | graphics | 中 |

**G1**：SDF 只解决「画出来的边缘」。圆角面板里滚动的子项、图片、下拉阴影仍会被
矩形 scissor 切出直角，溢出到圆角之外。需要先出方案（stencil / 逐图元裁剪 / 负空间），
大概率要动 `DrawList::set_clip` 的语义。

**G2**：P0 的前置之一是字体纹理从 `eR8G8B8A8Srgb` 改 `UNORM`（距离是数据），
这会影响 `test_ui_style_snapshot` / `test_ui_render_snapshot` 两个基线（需重录）。

**G3**：产品真实需要的图标（保存 / 打开 / 撤销 / 重做 / 网格 / 相机 …）尚未烘焙。
形状复杂到几何难写时接 SVG（`msdfgen-ext` 有解析，需 tinyxml2；或引 nanosvg 单头）。

## UI 视觉 / 滚动后续

- [ ] 间距 token 收敛：`page_gutter` / `section_gap` / `card_padding` / `control_gap`
- [ ] `ui_demo` 两列布局支持窄窗口自动单列
- [x] `Table` / `TreeView` / `FileBrowser` 补 stable scrollbar gutter
- [x] 统一滚轮速度与 Shift + 滚轮横向滚动
- [ ] 评估滚动条宽度、命中区域和 hover cursor
- [x] 数据视图减少多层嵌套滚动条

## 新图元体系完善路线

原则：旧 UI 与 `pixel_light_studio` 暂不迁移；先把新体系自身补完整。

- 光栅化模式：`Crisp` / `Smooth`
- 线宽缩放策略：`Quantized` / `Continuous` / `FixedPhysical`

### 阶段 A：Crisp 图元

- [x] 任意角度 Crisp 线段像素化
- [x] Crisp 折线（连接处去重、半透明不叠色）
- [x] Crisp 圆/圆弧像素化（`append_crisp_disk` / `append_crisp_circle` / `append_crisp_arc`）
- [x] Crisp 填充与边框共享物理像素坐标
- [x] Crisp 最小尺寸退化与低缩放验证

### 阶段 B：Smooth 图元

- [x] SDF 线段/胶囊，支持 Butt / Square / Round cap
- [x] SDF 折线，支持 Miter / Bevel / Round join（内部 Butt 段 + Triangle SDF join + miter limit 退化）
- [ ] SDF 折线半透明连接处单次覆盖（当前段与 join 为独立图元 重叠会二次混合）
- [x] SDF 圆/椭圆/圆弧（圆角矩形圆 + Ellipse/Arc shader kind）
- [x] Stroke 对齐：Inside / Center / Outside
- [ ] 线宽连续缩放与最小可见物理宽度
- [x] 小尺寸圆角/极短线退化

### 阶段 C：统一图元描述与策略 API

- [x] `Primitive` 描述：shape + fill + stroke + radius + raster + policy（`PrimitiveStyle`）
- [x] `draw_primitive(list, primitive)` 统一入口
- [x] `PrimitiveStyle` 完整启用 snap / width_mode / min_width（Crisp 光栅与 Smooth SDF 统一策略）
- [x] Crisp 光栅路径与 Smooth SDF 路径内部派发

### 阶段 D：裁剪体系

- [x] 基础矩形 scissor
- [x] Smooth `push_smooth_rounded_clip`（DrawList::push_rounded_clip + UI shader SDF 裁剪）
- [x] Smooth 裁剪 1px AA 余量
- [x] Crisp 裁剪物理像素整数边界（push_pixel_clip / push_crisp_rounded_clip）
- [x] 嵌套裁剪求交规则（矩形 scissor 求交 + shader 最多 4 层圆角 SDF 裁剪交集）

### 阶段 E：纹理/文字/混合边界

- [x] 纹理：像素图 Nearest / 图片 Linear 明确归属（TextureUsage → 槽过滤 + ImagePrimitive）
- [x] 文字：FontAtlas pixel_ratio + dynamic_sizes + pixel_snap（新增 TextSnapMode 显式策略）
- [x] 透明度/混合按绘制批次处理 不混入几何策略（push_opacity/批次状态 验证预乘只乘一次）

### 阶段 F：`primitive_demo` 展示台

- [x] 模式切换：Crisp / Smooth / Crisp+Fixed / 全部对比
- [x] 图元页：矩形、边框、正交线、斜线、折线、圆角矩形、圆/环、cap/join
- [x] 参数：ui_scale、线宽、最小物理宽度、缩放策略、snap
- [x] 保留网格/选框作为像素参考

### 阶段 G：测试与基线

- [x] CPU 测试：线宽、物理坐标、共享边界、角点、Crisp 栅格化、SDF clamp
- [x] GPU 快照：Crisp/Smooth 对比场景与 ui_scale 组合基线（0.75/1/1.5/2/4）
- [x] 保持 `test_ui_pixel_grid` 旧契约不变

### 旧实现迁移（后置）

- [ ] 新 API 与旧 API 并行
- [ ] 迁移 `pixel_light_studio` 选框/网格
- [ ] 迁移 `ui/paint/painters.hpp`
- [ ] 逐控件替换并重录 UI 快照基线
