# TODO

## 欠账（R / D 编号）

| 编号 | 内容 | 归属 |
|---|---|---|
| R15 | 文本 shaping：BiDi / 复杂字形 / 字体回退 / IME | ui |
| R17 | 序列化：二进制格式已定，资源引用待 CO-2 | cosine |
| D01 | 圆角抗锯齿：解析 SDF 已覆盖圆角/胶囊/边框/内阴影；图标走 MTSDF 图集。| ui |
| D03 | SceneView 椭圆/文字不随 rotation 旋转 | anim/ui |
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



| 编号 | 内容 | 归属 | 成本 |
|---|---|---|---|
| S1 | pipeline 设备级共享（现在每窗口各一份） | backend | 中 |
| S2 | 目录 / target 归位：`core/`、`platform/`、`events` 独立 target、`graphics` 分两层 | 全局 | 低 |
| S3 | `Renderer` 再抽 `ImageSlots`（922 行里还剩 ~100 行图片槽管理） | backend | 低 |
| S4 | `src/cosine/` → `src/editor/` 改名（现在 `cosine/cosine` 与项目同名） | cosine | 低 |

**S1**：`pipelines_` 是 `Renderer` 成员，创建依赖 `pipeline_layout_` +
`descriptor_set_layout_`（也是 Renderer 私有）。共享要把这三个一起上移到设备级。
当前代价：N 窗口 = N 份 pipeline，每份 ~20ms 创建（GPU 对象很小，不是显存问题）。
**只在真有 3+ 窗口需求时再做。**

**S2**：`graphics/display_scale.hpp`（平台/DPI 概念）与 `graphics/utf8.hpp`（编码工具）
应移到 `core/`；`backend/{asset_path,png_writer}` 与 `backend/window` 应移到 `platform/`；
`events/` 现在靠 `cosine_backend` 的 include 路径蹭进去，没有自己的 target；
`graphics/` 需要一个零 GPU 的 INTERFACE target 和一个带 FreeType 的 STATIC target。
纯搬家 + CMake，判据：`ctest` 全绿、快照不变。

**S3**：`ImageSlot` 的 image/memory/view + placeholder + descriptor 回写（`upload_texture` /
`clear_texture` / `update_image_slot_descriptors`）。无状态依赖，抽出来风险低。

---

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
