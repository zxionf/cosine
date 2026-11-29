# TODO

## 欠账（R / D 编号）

| 编号 | 内容 | 归属 |
|---|---|---|
| R14 | 单窗口 / 单 Renderer 假设 | backend |
| R15 | 文本 shaping：BiDi / 复杂字形 / 字体回退 / IME | ui |
| R17 | 序列化：二进制格式已定，资源引用待 CO-2 | cosine |
| D01 | 圆角抗锯齿：解析 SDF 已覆盖圆角/胶囊/边框/内阴影；图标走 MTSDF 图集。剩余项见 `docs/todo-graphics.md` | ui |
| D03 | SceneView 椭圆/文字不随 rotation 旋转 | anim/ui |
| D07 | 无自动保存 / 崩溃恢复 | cosine |
| D08 | 属性面板不显示动画求值结果 | cosine |

## 暂停池

| 项 | 挂起原因 | 重启条件 |
|---|---|---|
| 亚像素策略 | 需与 pixel_snap 做矩阵实验 | 有实测数据后 |
| TextSpan 文本片段 | 无富文本需求 | 编辑器行内多色 |
| SDF / MSDF | 圆角与图标已走 SDF；字体仍逐字号栅格化 | 超大字号 / 描边字体（见 docs/todo-graphics.md G2） |
| IME preedit | 无中文输入实测 | 真实输入法场景 |
| 缓动曲线可配置 | 四档够用 | 动画需求复杂 |
| SceneView rotation 单测 | 靠截图人工验收 | 旋转逻辑再改时 |