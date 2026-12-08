# GakuMotion UI 设计规范 (`DESIGN.md`)

> 本规范继承并细化 [GakuLoader 宿主与插件统一 UI 设计基线](../GakuLoader/dev/DESIGN.md)。若与通用设计模板冲突，以宿主基线与本文件为准。

---

## 1. 定位与模块级参照软件

`GakuMotion` 是嵌入式舞蹈动作、镜头、面部与舞台控制工作台。不同模块按功能密度分别对标成熟桌面工具，**不强制全页套用同一种布局**：

| 模块 / 页面 | 代码位置 | 参照软件 | 核心交互与视觉要求 |
|---|---|---|---|
| **左侧导航与状态顶栏** | `MotionSidebar.tsx`、`MotionStatusBar.tsx` | **VS Code** | 单色分组导航 + 左侧细选中条；单行状态栏仅呈现驱动角色、舞台、当前曲目与控制权状态，不加多余介绍 |
| **曲库列表与全局播放条** | `LibraryPage.tsx`、`TransportBar.tsx` | **网易云音乐桌面版 + Apple Final Cut Pro** | 高密度单行表格（`--gaku-row-height: 56px`）、悬停快捷操作、右键桌面菜单；顶部 `2px→4px` 全宽进度线；无封面时用中性图标占位，**禁止彩色渐变假封面** |
| **右侧播放控制与精细菜单** | `TransportRightControls.tsx` | **Apple Final Cut Pro** | 镜头/音效预设菜单仅显示名称与选中标记（不加描述小字）；精细播放控制使用标准 `DropdownMenu` + 子菜单，时间/帧号精确跳转走轻量 `Dialog` |
| **动作编排、表情与骨骼微调** | `MotionPage.tsx`、`DragFloat.tsx`、`NumberField.tsx`、`RotaryKnobCard.tsx`、`BoneSection.tsx` | **Blender 属性编辑器 + Unity Inspector** | 紧凑双栏标签-控件、数值框内部横向拖拽调参（`DragFloat`）、2x2 表情幅度旋钮、51 骨分组渐进折叠 |
| **镜头控制与舞台节点树** | `CameraPage.tsx`、`StagePage.tsx` | **Unity Scene/Inspector + Adobe Premiere Pro** | 4 段式镜头模式切换、紧实开关/色板行、可搜索节点树（`stage-node-tree`），保持高信息密度 |
| **设置与开发者实验页** | `SettingsPage.tsx`、`DeveloperPage.tsx` | **VS Code Settings** | 统一使用 `PropertySection` / `CollapsiblePropertySection` / `PropertyRow`，禁止把设置项改造成营销卡片网格 |

---

## 2. GakuMotion 专属工程与交互约束

1. **全 5 主题与 Token 保真**：
   - 使用 `@base-ui/react` 无头原语与 `frontend/src/index.css` 中对齐宿主 `GakuUiTheme 0..4` 的变量；`lib/utils.ts` 必须持续通过 `extendTailwindMerge` 保护 `text-gaku-*` 字号类，防止浅色主题按钮文字变黑。
2. **输入焦点与原生热键隔离**：
   - 所有文本/数值输入在聚焦编辑态必须通过 `shell.setTextInputActive` 通知原生端抑制 Win32 热键（`F9`/`F10`/`,`/`.` 等），并在 `blur` 与 `Escape` 取消时可靠复位。
3. **文案克制约定**：
   - 不在 `MotionPage` / `CameraPage` / `StagePage` / `SettingsPage` 顶部加功能引导副标题或教学横幅。
   - 不使用「骨骼映射 (Bone Mapping)」类双语括号；英文与繁中/简中/日文严格走统一词表。
   - 未加载曲目或功能受限时，用简短明确的状态行/禁用原因提示代替空洞安慰语。
4. **原生/Web 联调与验收**：
   - 前端改动必须通过 `tests/run_frontend_tests.ps1`；涉及桌面视觉或交互结构调整时，需同时在暗色与 `paper` / `apple-light` 主题下抽检截图（独立预览或 `GakuAutoTools` 实机 `present` 抓帧），并确认从 `GakuMotion` 切回原生 Manager 时无 WebView2 画面残留。
