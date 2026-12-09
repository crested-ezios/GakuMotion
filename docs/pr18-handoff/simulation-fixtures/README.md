# PR #18 脚贴地与静态根高合成对照

重用完成评测时的四个夹具源码。输入是代码生成的骨链、鞋底点、地面与帧序列。程序从归档中读取固定的上游 `9cec530` 和历史 PR `dc84c72` 生产头文件，各自编译。Windows x64 Developer PowerShell 需提供 MSVC、Windows SDK、Git 与 PowerShell 5.1 或以上版本。

在有完整历史的 GakuMotion 克隆中运行以下命令。浅克隆如缺历史对象，先取得上游历史和原 PR 引用，再核对两个完整 SHA。也可在任意克隆用 `-Repository` 指定路径。

```powershell
git fetch origin dev refs/pull/18/head
& ./docs/pr18-handoff/simulation-fixtures/run-comparison.ps1 -Repository . -OutputDirectory ./build/pr18-evaluation
```

每轮离线夹具会在输出目录分别生成 5 行纯求解、1,000 行动态接触和 13 行静态根高 CSV，留存所用 SHA、MSVC 编译情况与退出状态。

| 对照 | 关注点及此阶段结果 |
| --- | --- |
| `pure_solver` | 同一髋、膝、踝及目标下，三种非退化可达情形均保持膝侧，最大踝 FK 误差 0.00191 mm。直腿退化情形下上游 Ozz 回退，PR 以足前向补膝平面。超出可达范围的行应读限幅标记。 |
| `contact_compare` | 检查左右脚同输入、接触、脚滑、落地与滚动。左脚 `cycle` 第 26 帧从 −3 mm 到上游 0 mm、PR +0.1 mm。右脚 `cycle` 第 46–74 帧为夹具的匀速编舞滑步，上游保留原姿，PR 判为支撑，最多 4.9 mm 的垂直写入。两组的腾空样例无写入。 |
| `static-root` | 鞋底几何齐全时 PR 可校正部分净空。单侧几何缺失和旧世界空间 v2 样例，最低净空从上游 −5 mm 变成 PR −35 mm。匹配 +10 mm 标记的合成样例从 +5 mm 变为 −25 mm。缺骨骼与 v1 两版走既有回退。 |

当前取舍为沿用上游接触与根高。解析纯解作为候选研究；进入运行时前需在固定鞋、地面和镜头下补真实网格对照。 [专项评测](../simulation-evaluation.md)
