# GakuMotion PR #18 云端 HANDOFF

交接快照为 2026-12-09。接手目标是整个 PR #18 的主题化吸收专项。产品范围、维护原则和全部九类的工作状态见[吸收策略](absorption-strategy.md)与[功能台账](ledger.md)。提交级证据见[第一阶段全量审计](commit-audit.md)。

## 冻结基线

| 参考 | SHA 或状态 |
| --- | --- |
| PR #18 的原始目标 `main` | [`a1ca5b61e0595625c51b4427611f51e362e5e0bb`](https://github.com/crested-ezios/GakuMotion/commit/a1ca5b61e0595625c51b4427611f51e362e5e0bb) |
| 已完成审计的 PR head | [`dc84c72ac4f3c2d8771697670f8f115ad6493c55`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dc84c72ac4f3c2d8771697670f8f115ad6493c55) |
| 四个主题分支的共同起点 | [`9cec5304ad634da9e0fab3a07acb087684f5d9c4`](https://github.com/crested-ezios/GakuMotion/commit/9cec5304ad634da9e0fab3a07acb087684f5d9c4)，发布交接时的 `dev` HEAD |
| PR 与上游 `dev` 的汇合点 | `728b5bf`。既有试算得到 48 个冲突路径。PR 对 `main` 有 307 个提交，其中 21 个为合并提交、10 个原 SHA 已在该 `dev` 的历史中。 |

新分支先核对当时远端 `dev`，评测复盘使用上述冻结 SHA。历史研究可用 `git fetch origin refs/pull/18/head` 取到 PR 引用，随后以固定 SHA 查阅差异。若 PR 引用移动，使用审计的固定 SHA 对应的 GitHub 提交页。 [PR #18](https://github.com/crested-ezios/GakuMotion/pull/18)

## 已推送的四个分支

以下提交均已在 GitHub 对应主题分支上，**尚未合入 `dev`**。每项保留来源和作者签注。详细验证条件、结果和下一步见[验证与复现](verification.md)。

| 功能 | 分支与 HEAD | 来源 |
| --- | --- | --- |
| 预览后播放、拖动后等待原生位置 | [feat/pr18-web-transport](https://github.com/crested-ezios/GakuMotion/tree/feat/pr18-web-transport) · [`5f5315031f912237216f9d82057c5ef8ad9d7504`](https://github.com/crested-ezios/GakuMotion/commit/5f5315031f912237216f9d82057c5ef8ad9d7504) | `41154e8` / `2fd858a` |
| .gkclip 局部骨骼覆盖 | [fix/pr18-gkclip-local-rotation](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-gkclip-local-rotation) · [`7f850d523bd91478a19d6afaa76de6baaf7aa17d`](https://github.com/crested-ezios/GakuMotion/commit/7f850d523bd91478a19d6afaa76de6baaf7aa17d) | `395da3f` |
| 含空格路径的备用 MSVC 构建 | [fix/pr18-portable-msvc-path](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-portable-msvc-path) · [`1f2c247d57d7f54ffe262331549f55af46f924fc`](https://github.com/crested-ezios/GakuMotion/commit/1f2c247d57d7f54ffe262331549f55af46f924fc) | `0268379`，另补备用链接器的 `shell32.lib` |
| 导入事务目录归属 | [fix/pr18-import-commit-attribution](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-import-commit-attribution) · [`15db9378d0bcb9d82da6add44ba769d256632183`](https://github.com/crested-ezios/GakuMotion/commit/15db9378d0bcb9d82da6add44ba769d256632183) | `e9d2af1`，转入稳定性板块 |

## 接手顺序

1. 读取[台账](ledger.md)中所有九类状态。先完成能在当前云端环境运行的静态核对、编译脚本准备、前端合成验证和测试设计。已有的 307 条审计编号和结论可直接使用。
2. 将需要原生工具链的用例指派给 Windows 构建环境。四个主题各自在其提交上复核。准备好首个原生专项的两套同输入夹具后，再讨论纯求解器试验接入。候选的静态根高和动态脚贴地各自门控和验收。
3. 并行研究 GakuStage v1.1.2 首次背景所有权交接、摄影棚 Stopped 的可选 BGM 静音、现有 Stage 搜索的四语功能词扩展。Stage 功能继续处于调查阶段。灯光保持 GakuLTM 归属。Live 接管和 Meni 专用演出留在下游。
4. 需要候选加载、WebView2 实景或视觉 A/B 的项目交给本地游戏与 GakuAutoTools。上一次实机预检通过 `title_to_home`，`home_to_dance_room` 在 `Photography` 场景名条件超时。候选未部署，游戏已退出。下一次先验证当前安装版本实际报告的场景和演员再继续。
5. 每完成一个独立主题就更新台账，记录验证平台、输入、证据范围和是否具备提交下一层分支的条件。工作语言为中文。

本分支发布交接文档和公开复现说明。历史本地材料的技术条件已写成可重新构造的样本与测试入口。
