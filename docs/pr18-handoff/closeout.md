# PR #18 第二阶段完成报告

2026-12-09。选择性吸收以 `9cec5304ad634da9e0fab3a07acb087684f5d9c4` 为实施起点。功能按独立 PR 交付，合并提交保留各主题的原始提交、贡献者署名及 PR #18 来源。 [原始 PR #18](https://github.com/crested-ezios/GakuMotion/pull/18) · [307 条冻结审计](commit-audit.md)

## GitHub 交付和合入后回归

| 功能 | 远端分支和 PR | dev 合入提交 | 合入后的 Windows 回归 |
| --- | --- | --- | --- |
| GKCLIP 局部空间覆盖 | [fix/pr18-gkclip-local-rotation](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-gkclip-local-rotation) · [#21](https://github.com/crested-ezios/GakuMotion/pull/21) | [`d6cd7d9273cda8c7cecb8cb0f4c42e4c2361ed12`](https://github.com/crested-ezios/GakuMotion/commit/d6cd7d9273cda8c7cecb8cb0f4c42e4c2361ed12) | release Core 3090/3090、AutoTools 419/419、stage-load 88/88、Ozz 和 ImGui 语法检查通过。 [Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48234049048) |
| 含空格路径的备用构建 | [fix/pr18-portable-msvc-path](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-portable-msvc-path) · [#20](https://github.com/crested-ezios/GakuMotion/pull/20) | [`a85e0479ccc0527d6f0d5002f9918fa82537d22f`](https://github.com/crested-ezios/GakuMotion/commit/a85e0479ccc0527d6f0d5002f9918fa82537d22f) | Windows PowerShell 5.1、显式备用 MSVC 路径、含空格输出目录，Runtime 编译与链接通过。 [Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48234360773) |
| 播放预览与原生拖动回执 | [feat/pr18-web-transport](https://github.com/crested-ezios/GakuMotion/tree/feat/pr18-web-transport) · [#22](https://github.com/crested-ezios/GakuMotion/pull/22) | [`dc691c38ab26fb2f473262c68b1adc97733b890b`](https://github.com/crested-ezios/GakuMotion/commit/dc691c38ab26fb2f473262c68b1adc97733b890b) | 前端 110/110、Web Bridge 445/445，TypeScript、预览和生产构建通过。 [Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48234435807) |
| 舞台节点本地化搜索 | [feat/pr18-stage-node-function-search](https://github.com/crested-ezios/GakuMotion/tree/feat/pr18-stage-node-function-search) · [#24](https://github.com/crested-ezios/GakuMotion/pull/24) | [`da65b0128e6f5fb4ae282acdc941e9bf4f2f12fd`](https://github.com/crested-ezios/GakuMotion/commit/da65b0128e6f5fb4ae282acdc941e9bf4f2f12fd) | 前端 111/111，TypeScript、预览和生产构建通过。 [Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48234514331) |
| 并发导入归属与草稿生命周期 | [fix/pr18-import-commit-attribution](https://github.com/crested-ezios/GakuMotion/tree/fix/pr18-import-commit-attribution) · [#23](https://github.com/crested-ezios/GakuMotion/pull/23) | [`3c0901e969b12538c23bdb3db11e9da945dcfc76`](https://github.com/crested-ezios/GakuMotion/commit/3c0901e969b12538c23bdb3db11e9da945dcfc76) | 前端 123/123、Web Bridge 486/486，TypeScript、预览和生产构建通过。 [Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48235038187) |

五个合入提交的 GitHub Windows Actions 均成功，包含原生运行时与契约、NativeAOT、前端三个任务。收尾时的 `dev` 另跑了本机前端 123 项与 Web Bridge 486 项。随后含舞台背景交接的 `dev@15419a9` 组合包已通过四项实机复验和两项迟到回执补测。 [最新组合包复验](combined-acceptance-15419a9.md) · [独立候选实机](live-acceptance-2026-12-09.md) · [验证与复现](verification.md)

## 本地和远端分支

- 五个主题合入时，远端与主工作区本地 `dev` 均为 `3c0901e969b12538c23bdb3db11e9da945dcfc76`。原 PR #18 作为出处保留，收尾时本地与远端 `main` 为 `a1ca5b6`。
- 播放和导入沿用早先的已推送远端分支。播放从 `5f53150` 快进至 `defeba4`，运行时代码是 `02b1c4f`。导入以 `15db937` 为祖先，实机基线 `5e5f914`，保留两套桥接契约后同步到经复验的主题头 `07466499`。本地草稿 `4e386de` 与 `6fc217a` 的稳定 patch-id 相同，已包含在联合交付。
- GKCLIP 和备用构建分支分别保留在 `7f850d5`、`1f2c247`。节点搜索发布 `d38c80b`。历史实机 worktree 的原测试提交、独立草稿和冻结 PR 引用均留存。
- 盘点时，主工作区 `dev@9cec530`、`main@a1ca5b6`、原四主题 worktree，以及云端续接的九个候选或参考 checkout 无未提交修改。主工作区 `dev` 已从起点快进至最终合入点。原始主题、实机与历史 worktree 保留在自己经过验证的提交。
- 五个原生模拟评测分支 `feat/pr18-foot-grounding-eval`、`feat/pr18-forearm-sleeve-eval`、`feat/pr18-native-facial-eval`、`feat/pr18-native-quartz-eval`、`feat/pr18-photography-swing-eval` 均保持在 `9cec530`，仍为本地占位分支。合成夹具和取舍已放入 GitHub 交接，不涉及运行时默认。
- 可独立撤回用户功能的单位是各 PR 的合入提交。导入分支为兼容上一步的播放桥更新了基线，PR 差异仍是单独的导入主题。交接使用专用 `docs/pr18-handoff` 分支。

| 本地保留分支或采样点 | 核对结果 |
| --- | --- |
| 原四主题 worktree | 播放 `feat/pr18-web-transport@5f53150` 与导入 `fix/pr18-import-commit-attribution@15db937` 保留早期本地快照。远端对应分支已包含后续实机成果。GKCLIP `7f850d5` 和备用构建 `1f2c247` 与远端主题头一致。 |
| 云端续接工作 | `fix/pr18-web-scrub-ack@defeba4`、`fix/pr18-import-joint@5e5f914`、`fix/pr18-import-draft-session@4e386de` 和 `feat/pr18-stage-node-function-search@d38c80b` 保留。前三项的功能已分别由播放和导入 PR 交付。 |
| 分离检出与评测输入 | 早期主题分离检出为 `5f53150`、`7f850d5`、`15db937`、`1f2c247`，历史 PR 为 `dc84c72`。它们继续作为实机对照与来源定位。 |

## 九大板块处置

| 板块 | 此阶段状态与未交付原因 |
| --- | --- |
| 1. 交互与工作流 | 播放预览、拖动回执及舞台节点搜索完成主题交付。已有编队、槽位、删除保护与摄影对焦复用上游。布局、面向相机与按演员持久化等待明确的使用场景和生命周期证据。 |
| 2. 通用稳定性与构建 | GKCLIP 局部旋转、备用 MSVC 路径、导入并发与草稿分别完成主题交付。Live 耦合的优化留在下游，反射初始化和异常记录等待上游复现。 |
| 3. Live、相机与音频 | 明确跳过 Live 接管。保留已存在的 Camera Authority、录制时钟和音频服务。唯一待研究音频候选为摄影棚停止态可选的原生 BGM 静音，须完成所有权及恢复听验。 |
| 4. 舞台、Timeline 道具与 GakuStage | Motion 管理演出时钟、动作、摄影与现有本地舞台设置，GakuStage 管理通用舞台包、外部道具及渲染，协作走公共契约。首次背景接管、失败回退、卸载与离场仍待实机。Meni 专项留在下游。 |
| 5. 灯光、Art-Net 与 QLC+ | 交由 GakuLTM 生态。本轮明确跳过灯光移植，保留舞台依赖出处。 |
| 6. 原生模拟、表情、脚贴地与诊断 | 同输入对照支持保留上游默认。解析纯解、根高、表情、Swing、Quartz 与袖口保留研究，等待真实网格、稳定性或性能收益。内嵌桥交给独立 GakuBurstBridge。 |
| 7. 合并、运行时适配与测试恢复 | 异步拖动的独立部分已转交第 1 类。整包适配保留在下游，复用 actor/session、相机还原、容量和布局夹具。 |
| 8. 已有或行为重叠 | 默认使用上游实现。导入竞争修复存在独立收益，已转交第 2 类。 |
| 9. Fork 版本、文档与发布 | 下游保留版本、演示和打包。可独立复用的合成评测、诊断取证方法、源码归属与许可记录已整理在交接中。 |

[逐功能状态、来源、依赖与剩余条件](ledger.md) · [舞台职责](stage-boundaries.md) · [相机、音频、集成和许可](camera-integration-provenance.md) · [可重跑的合成对照](simulation-fixtures/README.md)

## 下一阶段验收顺序

1. 四项组合包实机和两项迟到回执补测已完成。后续可针对其他实景舞台别名和手腕网格外观做独立验证。 [最新组合包复验](combined-acceptance-15419a9.md)
2. 用 GakuAutoTools 比对新旧 GakuStage 背景所有权的首次交接、失败、卸载和离场恢复。若有可复现缺口，单独处理现有公共接口。摄影棚停止态 BGM 候选需从原声、导入音频、拍照暂停和离场恢复核验。
3. 如重启模拟专项，先用合成夹具锁定基线，再选真实鞋底、地面、角色和镜头做同输入 A/B，记录 CPU p95/p99、编舞保真和恢复。缺失几何、载体坐标和标记优先级仍是根高方案的门槛。
