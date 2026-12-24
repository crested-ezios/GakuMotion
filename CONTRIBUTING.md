# 贡献指南

提交代码前请先看一眼下面的分支流程和规范。

## 分支与发布

- `feature/*`（如 `feat/<name>`、`fix/<name>`）：功能开发与试验分支，不保证稳定性。
- `beta`：预览整合分支，用来汇总试验性功能和待完整实机验收的改动。建议定期同步 `dev`；要合回 `dev` 的功能，请从 `beta` 切出新分支单独提 PR，不要直接把 `beta` 作为 PR 源分支。`beta` 发版可使用 `beta-YYYYMMDD-<sha>` 或 `vX.Y.Z-beta.N` tag，Release 必须勾选 `Pre-release`、不要设为 `Latest`，标题中明确标识 `Beta`。
- `dev`：主开发集成分支，要求基础工程质量和 CI 全绿。尚未完成实机验收的实验性功能默认关闭。
- `main`：稳定版和候选正式版分支，内容来自验证过的 `dev`。从 `dev` 合并到 `main` 请走 Merge commit PR，不要 Squash，热修补丁记得合回 `dev`。`main` 发版用 `vX.Y.Z` 或 `vX.Y.Z-rc.N` tag，可标记为 `Latest`。
- `vX.Y.Z` tag：通过发布验收的正式源码节点。
- GitHub Release：对外发布的版本包，需要明确区分 `beta`（`Pre-release`）和 `main`（`Latest` / RC）。

## 提交要求

1. 提交保持单一、清楚：一个 commit 只做一件事，说明改了什么。
2. 不要提交构建产物和缓存：包括 `build/`、`bin/`、`obj/`、`.dll`、`.exe`、临时日志以及 `__pycache__/`、`*.pyc`。
3. 不要提交敏感或未授权内容：包括未授权的游戏资源、专有着色器或模型、私有研究数据、Token、凭据和本机绝对路径。
4. 提 PR 前先自测：确保核心单元测试、舞台加载检查以及相关 CLI 或编排测试都能通过。
