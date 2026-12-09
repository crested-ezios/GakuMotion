# PR #18 验证与复现

结果区分源码证据、离线合成回归、Windows 产品构建、候选在游戏进程内加载和实机验收。 [合入后的回归结果](closeout.md) · [最新组合包实机证据](combined-acceptance-15419a9.md) · [独立候选实机证据](live-acceptance-2026-12-09.md) · [九类工作台账](ledger.md)

## 按运行环境分工

| 环境 | 可执行的工作 | 交付记录 |
| --- | --- | --- |
| 通用云端，含 Linux | 从冻结 SHA 查阅差异、契约和许可证，整理候选依赖，设计合成评测和测试。用 Node 24 在 `frontend` 执行 `npm ci --ignore-scripts --no-audit --no-fund`、`npm run typecheck`、`npm test`、`npm run preview:build`。有 .NET 8 SDK 时可运行相容的托管夹具。 | 记录操作系统、依赖版本、实际命令和结果。Node mock 预览、托管夹具和源码推断分别记账。 |
| Windows 构建机或 Windows CI | 使用 MSVC x64、Windows SDK、`global.json` 指定的 .NET 8 和 Node 24。运行 Preflight、Runtime、Contracts、Web Bridge、release core、NativeAOT 和离线 UI 打包。路径回归需走 Windows PowerShell 5.1 及备用 `cl.exe` 入口。 | 记录提交、工具链、通过/失败/跳过和产物 SHA256。常规 CI 和含空格的备用入口分别记录。 |
| 本地 Windows 游戏与 GakuAutoTools MCP | 使用已安装游戏、匹配的插件、授权测试素材及受控摄影场景。完成真实 WebView2、原生加载、相机/音频恢复、跨插件租约、表情/服装/脚底视觉和性能对照。 | 记录候选加载哈希、版本、Ready、角色和场景条件，随后记录操作、结果及恢复。环境缺席时保留待实机。 |

[Windows 工作流](../../.github/workflows/windows-msvc.yml) 给出构建矩阵。

## 第一版四个主题分支的历史验证

表中待验收项来自第一版交接。当前进展见[完成报告](closeout.md)和[实机验收](live-acceptance-2026-12-09.md)。

| 主题与 SHA | 已观察结果 | 待验收 |
| --- | --- | --- |
| 播放条 `5f53150` | TypeScript、Vitest 108/108、生产/预览构建和 Web Bridge 439/439。在 Dark、Paper、Apple Light 的 Edge 合成预览核对首帧定位、键盘拖动及恢复播放。 [Windows Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48110381890) | WebView2 真正的快照延迟、权限变化、暂停/回跳连点。旧全量截图脚本的「关闭精细控制」定位过期，定向验证已覆盖本次交互。 |
| 局部骨骼覆盖 `7f850d5` | 新增用例的局部空间断言在旧实现失败，世界空间通过。修复后 Core 3090、AutoTools 419、stage-load 88 项通过，Ozz、ImGui 语法和 Runtime 构建通过。符号链接夹具因权限跳过。 [Windows Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48109967300) | 用可控的 `.gkclip` 及已旋转父骨比局部与世界覆盖，核对实际 DLL。 |
| 备用构建 `1f2c247` | 原 `/Fo` 在含空格路径触发 LNK1181。修正分隔符后暴露 ShellExecuteW 链接错误，补 `shell32.lib` 后 Runtime 生成 DLL。 [Windows Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48109966927) | 该主题范围为备用构建与链接。 |
| 导入归属 `15db937` | 并发额外目录让旧代码 6 个归属断言失败。修复后 Runtime、Web Bridge 479/479、托管 EditTrackTests 45/45。另覆盖普通同名、旧轮询器多候选。 [Windows Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48111003822) | 用隔离曲库复验 UI 回执、选中项和封面都指向事务实际提交目录。 |

四个 Actions 链接均已核对为对应 head 的成功运行。原 PR 的 GitHub Actions 仍在等待维护者批准。作者报告该 PR 的 Runtime 和 release tests 通过，`Contracts` 的 actor visibility 夹具缺少生产头访问的 `stageHiddenActorModels`、`player` 和 `ensemble`。 `dc84c72` 只修复另一处 stage-load 编译输入。 [原 PR Actions](https://github.com/crested-ezios/GakuMotion/actions/runs/48069338764)

### Windows 重跑

在相应功能分支的仓库根目录执行。使用独立 checkout 或脚本支持的 `-OutputRoot` 隔离产物。备用构建使用该机器的 Visual Studio 安装目录作为 `-PortableVisualStudio`，并刻意使用含空格的 `-OutputRoot`。

```powershell
powershell -NoProfile -File ./tests/run_frontend_tests.ps1 -Dependencies Auto
powershell -NoProfile -File ./tests/run_web_panel_tests.ps1
powershell -NoProfile -File ./tests/run_release_tests.ps1
powershell -NoProfile -File ./build.ps1 -Target Runtime
powershell -NoProfile -File ./build.ps1 -Target Contracts
powershell -NoProfile -File ./build.ps1 -Target NativeAOT
dotnet run --project ./interop/EditTrackTests/GakuMotion.EditTrackTests.csproj
dotnet run --project ./interop/MikuRawSourceTests/GakuMotion.MikuRawSourceTests.csproj
python -B -m unittest discover -s tools/forearm_capture_receipt -p 'test_*.py'
```

## 原生试验可复用基线

- `9cec530` 的 release Core 3088、AutoTools 419、stage-load 88 项通过，另过 Ozz 与 ImGui 语法。MikuRawSourceTests 93 项、腕部回执 34 项通过。
- 独立 GakuBurstBridge `2c06b78` 的 C ABI 和 Core 通过，Quartz 379、袖部读回 25、多上下文 79。复跑入口为提供方的 `build.ps1 -RunTests`。 [固定版本](https://github.com/crested-ezios/GakuBurstBridge/tree/2c06b78ae37939ea09a2da67c82f7f0149c666b7)
- PR `dc84c72` 的解析脚贴地原夹具 26 项通过。原合成两组腿长约 −20 mm 的穿地校正到 +0.100 mm，腾空无写入。两套方案已做同输入合成对照，游戏内鞋底及视觉 A/B 继续待验。 [同输入夹具和判定](simulation-fixtures/README.md)

### 从公开 PR 恢复原脚贴地测试

使用固定 PR head 的独立 checkout。以下临时主程序复用原 `tests/test_foot_grounding.hpp`，只调用 `TestFootGrounding()`。历史构建用 MSVC 14.53 和 Windows SDK 10.0.26100.0。

```cpp
#include <cstdio>
static int assertions = 0;
static int failures = 0;
static void BeginTest(const char* name) { std::printf("=== %s ===\n", name); }
static void Check(bool pass, const char* description) {
    ++assertions;
    if (!pass) {
        ++failures;
        std::printf("FAIL %s\n", description);
    }
}
#include "test_foot_grounding.hpp"
int main() {
    TestFootGrounding();
    std::printf("Checks: %d pass, %d fail\n", assertions - failures, failures);
    return failures != 0;
}
```

把以上临时主程序保存在 PR checkout 内的 `build/foot-grounding-fixture.cpp`。在 Microsoft x64 Developer PowerShell 从该 checkout 根目录运行。

```powershell
cl /nologo /std:c++20 /utf-8 /EHsc /Isrc /Iinclude /Itests /Ideps/KineTexture/src /Fobuild/foot-grounding-fixture.obj /Febuild/foot-grounding-fixture.exe build/foot-grounding-fixture.cpp
if ($LASTEXITCODE -ne 0) { throw 'foot-grounding fixture compilation failed' }
& ./build/foot-grounding-fixture.exe
```

## 本地游戏验收与恢复

1. 用 GakuAutoTools MCP 的 `gaku_status` 和 `gaku_motion_status` 检查运行时 Ready、`protectedContext`、角色/阵型、时钟与相机，随后发现本次实际工具 schema。连接器未挂载时使用提供方 `python/gaku_mcp_server.py` 的 stdio JSON-RPC，调用 `initialize`、`tools/list` 与 `tools/call`。 [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools) · [Motion 工具手册](../MCP_TOOLS.md)
2. 使用现有 `title_to_home`、`home_to_dance_room` 和 `gaku_wait_for`。本轮成功进入摄影棚三人舞蹈教室，以场景、演员 roster 和 Motion 状态确认验收条件。
3. 采用相应主题产物，只在授权且可自动验收的环境部署。根据[安装结构](../INSTALLATION.md)备份配套 DLL、Web UI 和必要设置，确认部署前后 SHA256。实验结束恢复后再次比对。游戏操作走 MCP，保持购买、清缓存、账号重置和退场等不可逆操作的拦截。
4. 播放与摄影音频查看实际时钟及所有权。视觉专项先用 `gaku_capture_diff` 与少量 ROI 数值确认变化，再做同演员、同源时刻、同镜头的同步连续对照。相机和跨插件验证同时覆盖拿不到租约、早退、切场、卸载、失败回滚及恢复后的现有功能。
5. 台账区分「Windows 构建通过」「候选已加载」「实机交互通过」「视觉 A/B 通过」。具体实机路径与留待复验的时序见[本机验收](live-acceptance-2026-12-09.md)。
