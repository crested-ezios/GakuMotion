# GakuMotion PR #18 云端 HANDOFF

2026-12-09 更新。五个主题的分支、PR、合入 SHA 和回归证据见[第二阶段完成报告](closeout.md)。导入、拖动、舞台搜索和手腕读回见[实机验收](live-acceptance-2026-12-09.md)。接手整个专项时，以[功能台账](ledger.md)和[吸收策略](absorption-strategy.md)确定下一项，再按[第一阶段全量审计](commit-audit.md)追溯来源。

## 冻结基线

| 参考 | SHA 或状态 |
| --- | --- |
| PR #18 的原始目标 `main` | [`a1ca5b61e0595625c51b4427611f51e362e5e0bb`](https://github.com/crested-ezios/GakuMotion/commit/a1ca5b61e0595625c51b4427611f51e362e5e0bb) |
| 已完成审计的 PR head | [`dc84c72ac4f3c2d8771697670f8f115ad6493c55`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dc84c72ac4f3c2d8771697670f8f115ad6493c55) |
| 五个主题分支的共同起点 | [`9cec5304ad634da9e0fab3a07acb087684f5d9c4`](https://github.com/crested-ezios/GakuMotion/commit/9cec5304ad634da9e0fab3a07acb087684f5d9c4)，发布交接时的 `dev` HEAD |
| PR 与上游 `dev` 的汇合点 | `728b5bf`。既有试算得到 48 个冲突路径。PR 对 `main` 有 307 个提交，其中 21 个为合并提交、10 个原 SHA 已在该 `dev` 的历史中。 |

新分支先核对当时远端 `dev`，评测复盘使用上述冻结 SHA。历史研究可用 `git fetch origin refs/pull/18/head` 取到 PR 引用，随后以固定 SHA 查阅差异。若 PR 引用移动，使用审计的固定 SHA 对应的 GitHub 提交页。 [PR #18](https://github.com/crested-ezios/GakuMotion/pull/18)

## 接续工作

1. 从[完成报告](closeout.md)核对当前 `dev` 与独立 PR，再从[台账](ledger.md)选择单项。有来源的候选以原始 SHA 或审计索引取证。
2. 先在最终 `dev` 组合包复跑已交付功能，再验收新旧 GakuStage 的首次背景接管与失败回退。舞台包、Timeline 道具和渲染属于 GakuStage，Motion 提供既有摄影和时钟契约。灯光属于 GakuLTM，Live 播放接管维持跳过。
3. 音频只保留摄影棚停止态的可选原生 BGM 静音候选。原生模拟保留当前默认，同输入评测和网格、性能、恢复证据满足后再决策。
4. [验证与复现](verification.md)区分云端、Windows 构建和本地游戏。实机复验使用 GakuAutoTools、真实 WebView2 与授权合成素材，部署前留备份，结束后核验恢复。
