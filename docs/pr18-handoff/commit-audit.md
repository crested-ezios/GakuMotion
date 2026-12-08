# GakuMotion PR #18 提交分类

本文件保存第一阶段结论与编号。后续分类决策及验证状态见[功能吸收台账](ledger.md)。

审查日期 2026-12-09。范围为 `main` `a1ca5b6` 到 PR head `dc84c72`。移植比对基线为 `origin/dev` `9cec530`。

**建议从 `dev` 拆小 PR，先审播放交互、骨骼旋转和备用构建。** PR 指向 `main`，涉及 307 个提交、483 个文件，增加 82,755 行、删除 20,158 行。Git 统计为 286 个普通提交和 21 个合并提交。将同一 PR head 在本地与 `origin/dev` 做三方合并试算，报告 48 个冲突路径，涉及 Core、Web bridge、构建和 Stage ABI。共同祖先是 `728b5bf`，有 22 个 dev 提交不在 PR 历史中。[PR #18](https://github.com/crested-ezios/GakuMotion/pull/18)

## 上游审查顺序

| 优先级 | 建议拆分 | 提交与验收边界 |
| --- | --- | --- |
| 第一批 | 播放条 | `41154e8` 的预览后播放与 `2fd858a` 的 seek 等待显示。现有 dev 和 PR 最终版本都把 Preview 发给仅接受 Paused 的 `Resume()`。测试首帧预览、暂停继续、连续拖动和延迟快照。 |
| 第一批 | 局部骨骼旋转 | `395da3f` 在 `.gkclip` 局部旋转分支乘局部偏移。移植到 dev 的 `GkIdolBoneTarget.inl`。保留旋转父骨下局部和世界空间的测试。 |
| 第一批 | 备用构建参数 | `0268379` 将 `/Fo` 目录参数末尾改为 `/`，dev 和 PR 最终版本都仍用旧参数。用带空格的路径走实际 `cl.exe` 备用入口复核。 |
| 第二批 | 交互增量 | 固定舞台节点搜索（`86e2fcd`）、导入交互（`b4d0e11` / `6606138`）、朝向（`97b4238`）。用上游已有的 Web 入口、四语词典和槽位语义验证。`85e8b1d` / `7d011f9` 的槽位交换先比较当前行为。 |
| 单独审 | Live 接管和相机 | 保持自由相机、原生镜头、播放时钟、演员 roster 的所有权配对。`d44bda0` / `dca011e` 属于原生镜头链，`5acaede` 另加 render observer ABI。 |
| 单独审 | GakuStage 接口与舞台 | dev 已有 stage-input 和摄影背景所有权。可先评估 `efaf314` 的 stage-rig 骨骼/手部采样。外部舞台加载、道具时间轴与 Meni 专用演出各有不同验收输入。 |
| 单独审 | 灯光、Art-Net、QLC+ | 原生灯光、灯具覆盖和外部协议可分包审查，集成时 `e143df7` 要求共享 LateUpdate 租约。HTP 导出可处理归零帧，发送方无归零便断开时还有末帧保持。 |
| 实验 | 原生物理、表情与脚贴地 | Quartz（`3c2d507`）与原生 morph（`ffac6ac`）默认关闭。解析脚贴地（`90f0d05` / `9149bdb`）默认开启，`8723a8e` 另改整段动作的静态根高，关闭逐帧 IK 仍会生效。以当前 `0.080` 配准和默认关闭的 sole IK 分开对照。GakuBurstBridge 改动走独立仓库。 |

## 整包集成风险

- `16f2b68` 清理了 38 个在集成分支上已停用的上游拆分模块。`e623586`、`f5a0ef3`、`dc84c72` 是随后补回上游行为和构建参数的集成修复。直接比较两棵树，还能看到 dev 的一键重烘焙及牙齿预览、VMD morph 公共头文件缺失。三方合并能保留哪些行为，需要按上述冲突逐项决定。
- PR 描述报告 Runtime 和 release tests 通过，同时 `-Target Contracts` 在 actor visibility 编译失败。我核对了源码，测试替身缺少 `GkActorModelVisibility.hpp` 读取的 `stageHiddenActorModels`、`player` 和 `ensemble`。GitHub Actions #44 等待维护者批准，尚未执行任何 job。本次做源码审查与合并试算，编译、实机及跨插件验收仍待执行。[Actions #44](https://github.com/crested-ezios/GakuMotion/actions/runs/48069338764)
- fork 文档记录旧版 4.3.49-web 的场景力过滤在《雨后的鸢尾花》和《Star-mine》两场 Live 使用 SOS 做过视觉复测。这项证据适用于 `effea26` 所述过滤范围。[fork 实机记录](https://github.com/crested-ezios/GakuMotion/blob/dc84c72ac4f3c2d8771697670f8f115ad6493c55/docs/KNOWN_ISSUES.md)
- 交互拆出后先跑前端与 Web bridge 契约。原生拆包涉及所有权、生命周期或公开 ABI 时，另跑 Contracts、现有客户端兼容、实机的暂停/跳转/切场/退场。

## 分类总表

每个 SHA 只按主要用途计入一类。混合提交按备注提取可移植部分。上游重复类包括同 SHA、等效活跃路径及注明来源的适配，不能把该类数量当作精确重复数。

| 分类 | 提交数 | 处理方式 |
| --- | ---: | --- |
| 交互与工作流 | 25 | 优先审查可独立移植的交互。编队、相机和跨插件接入按当前 dev 契约验证。 |
| 通用稳定性与构建 | 5 | 优先提取能在 dev 的实际入口复现的问题。带有 Live 诊断或初始化改造依赖的改动按原功能包复核。 |
| Live 播放接管、相机与音频 | 31 | 独立审查。验证原生视角和时钟在接管、跳转、换曲及退出后恢复。 |
| 舞台、Timeline 道具与 GakuStage | 59 | 分开看通用舞台接口、外部舞台加载器与 Meni 场次专用内容。 |
| 灯光、原生灯具、Art-Net 与 QLC+ | 32 | 按独立功能包评估，检查写入所有权和回收路径。 |
| 原生模拟、表情、脚贴地与实验诊断 | 60 | 保留为独立试验，按模拟对象与执行顺序拆分。 |
| 合并、runtime 适配与测试恢复 | 46 | 追踪基线和依赖。这里的修复多用于让集成分支重新构建或对齐选定行为。 |
| 上游已有或行为重叠 | 29 | 以当前 dev 的入口为基准。复用有效回归测试，审查剩余的可复现差异。 |
| fork 版本、文档与发布 | 20 | 保留来源和适用范围。按上游版本体系单独整理需要的文档。 |

Git 作者统计为 54yq（WILD_BLANK）222、storyxy3 51、Exios 16、Codex 10、MyuriKanao 8。此处沿用 Git 作者字段。提交位置按该 PR 的 Git 拓扑顺序编号。

## 交互与工作流（25）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 29 | [`f6166c7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f6166c7f466381828bcc78251a8156d563c10db6) | Integrate dynamic ensemble cards into the upstream Motion page |  |
| 31 | [`2915f59`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2915f59e9ee08ced165e634dd6dad5fa01186972) | Show read-only primary placement and physics in ensemble |  |
| 41 | [`41154e8`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/41154e82dea16a7eb3a1cc42e789f698e7987184) | Start previewed motions and make follower cards removable | 取 `Preview → player.play` 及现成回归用例。该分流在 PR 最终版本中丢失。 |
| 44 | [`86e2fcd`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/86e2fcd883302f4b9b0881ac60694340caef02a5) | Add searchable function labels to fixed stage nodes | 固定舞台节点搜索。移植到现有 Stage 页面时接四语词典。 |
| 60 | [`5943edd`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5943edd1b2b76823ac9785c8ffa6bfe478d030f1) | Add three-character assignment and synchronized sampling foundation |  |
| 61 | [`6ad9b13`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/6ad9b13a8c9fe0f0666c17f04f14a965d2287a54) | Add synchronized three-character playback |  |
| 62 | [`1f1b37c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1f1b37c49bfafdf9c676eb77558c9af8e644119e) | Add independent follower position controls |  |
| 63 | [`31deec6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/31deec6ba5979bdb117d33a9472753df624d1cdd) | Keep per-actor placement and add facing controls |  |
| 79 | [`d3a58fb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d3a58fb226054ecbec177977a22d5e401368a93a) | Rotate motion travel with placement facing |  |
| 80 | [`081af41`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/081af41159c090be4ff9697f47050048e7987b94) | Allow calibration of any detected scene actor |  |
| 82 | [`10c7ec7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/10c7ec7a5c9c88396406e2aaea171b0b57bfdd85) | Restore ensemble formation in primary actor coordinates |  |
| 86 | [`52cfc76`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/52cfc769af088f063f49bf7e770f62e9ce05bdce) | Save reusable ensemble position presets |  |
| 93 | [`8050af3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8050af3f93945a04bb5ade4c48fcdf54c5ccd2ce) | Integrate dynamic ensemble playback and Live diagnostics |  |
| 110 | [`b4d0e11`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b4d0e11ece674fba2b1e7a8fe33dfff292dc70e2) | Improve library import and delete dialog | 与 `6606138` 一起看。可单独评估同目录媒体识别。 |
| 111 | [`6606138`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/660613828dee6a29a4ee9adaccf0d9a9251edc11) | Keep one file import action in the library dialog | 单一选文件入口。基于 dev 现有导入和删除流程取交互差异。 |
| 116 | [`b964a1e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b964a1ef4f4b029bac3d9ca9086e2e51f897339b) | Simplify motion and stage workspace pages |  |
| 191 | [`74b1768`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/74b176845419393d61c87da6a91f66bfbecb96b4) | Add optional group camera, artwork editing and transport layouts | 拆出播放条布局和编队镜头。dev 已有封面编辑。 |
| 259 | [`97b4238`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/97b42385ea956f4380501342a2624b02bf1527b8) | feat(motion): add initial yaw and face-camera controls | 朝向交互可独立评估。`f5a0ef3` 已改变合入后的测试语义。 |
| 280 | [`e873bbf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e873bbf0233bfbc56653b3dcd5732d3984b54cde) | feat(web): expose shared formation and studio commands and keep fork RPC available | 编队和工作室接到 fork runtime，复用功能差异。 |
| 281 | [`3504911`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/350491112b0aea19b41badfd07607613b476236b) | feat(library): connect grouped track, cover and audio flows to the Web panel | 曲库、封面、音频接到 fork runtime，侧重当前功能缺口。 |
| 284 | [`74765be`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/74765bef8b7762d4ed820c0e3cde1d34c3f6d2ac) | feat(formation): drive imported group sources from the shared transport and roster |  |
| 285 | [`e01394d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e01394dd8c3a84729bcd6b27c456a1d85071f499) | feat(camera): expose studio focusing and native lens diagnostics |  |
| 287 | [`9bcc6af`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9bcc6af5a10c8274c67419538e17f40e8757d9ea) | feat(web): restore portrait and ScreenshotManager integrations | 移植肖像与 ScreenshotManager 交互到合入后的 runtime。 |
| 290 | [`e7740a4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e7740a4bed8b2d0c74996231fdbcd0a8e3379a32) | feat(web): synchronize loader language and background cover lookup |  |
| 292 | [`4b26daf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4b26daf183db7788b74889f6c90492ef7171c27a) | feat(facial): persist character-specific weights for existing formation slots |  |

## 通用稳定性与构建（5）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 32 | [`79a578b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/79a578b25d4d4caf28c8ccf66acd9f150fa7a6e9) | Preserve Live framing and reduce scene scan overhead | 与当前 Live 取景和舞台扫描实现耦合。 |
| 65 | [`395da3f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/395da3f3d30f61ffd55f74f24fb91b21f838f54d) | Fix local gkclip bone override frame | 移植到 dev 实际启用的 `src/idol/GkIdolBoneTarget.inl`，保留局部与世界空间测试。 |
| 89 | [`0268379`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/026837999784d99731aca914161c473b1f9460e4) | Fix portable runtime builds in paths with spaces | 取 `/Fo` 的结尾斜杠修正。PR 最终版本的备用构建仍是旧参数。 |
| 132 | [`04ac691`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/04ac691a572fc2cc689af40535e3275d731e7d3e) | Move Live trace writes off the Unity thread and profile frame phases | 将 Live 跟踪写盘移出 Unity 线程，随该诊断一起验收。 |
| 274 | [`a66cebc`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a66cebcc1e2d85b474ba31a7c62d1375053b4718) | refactor(runtime): resolve scene reflection before capture setup and log managed exceptions |  |

## Live 播放接管、相机与音频（31）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 15 | [`428ec72`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/428ec72f150c4d83daff8f1f492548a678086532) | Hold original Live animation clips one frame past their end |  |
| 16 | [`bfad809`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/bfad809ce64ffdb4e4da8fa4f92ed77171b96b6e) | Skip unconnected actor outputs when holding Live clips at their end |  |
| 17 | [`e7e63e0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e7e63e0446f41c42c27957053706adbd35a63e0d) | Preserve the Live actor clock across Motion timeline seeks |  |
| 18 | [`f6acc38`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f6acc38f306a48f9111f0c4f85ea950497ba45f1) | Keep Live animation holds through Motion track switches |  |
| 23 | [`634250e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/634250eaf082da5c8bc901d6ee3014cc18f73fe8) | Test Live takeover aspect ratio on GakuMotion fork 4.2 |  |
| 45 | [`ff030ee`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ff030ee55a1086e3df8536ac7ef239ad18f7e66a) | Clarify Live takeover and show native Live time |  |
| 47 | [`814731c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/814731c8f38a9e17fae1702acd9f6d8e6803fbce) | Disable Live depth of field automatically in VMD mode |  |
| 52 | [`c8ba5e6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c8ba5e6a69743b7ae5c3212941b7c2c5af3859a0) | Stabilize Live seeks and retain takeover when actors are added |  |
| 67 | [`13948cf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/13948cf1b491bfe27a7ae32b5706ed068e53e8ea) | Add Live takeover session safety coordinator |  |
| 69 | [`44cd59d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/44cd59d35a434d63bcd30ba49dd8c99b983bcac0) | Add verified Live API discovery and takeover driver |  |
| 71 | [`b2f3fcf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b2f3fcffe788262e5ce92beb7766894119d42d6d) | Show verified Live playback observation |  |
| 73 | [`34c553d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/34c553d842be2fcb08688fa104a5d89eba714b87) | Add read-only Live update diagnostics |  |
| 74 | [`2482ccd`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2482ccde2a4dffd7a661cd74d92cadc2e0c5ce19) | Add guarded Live pause controls for viewing |  |
| 77 | [`de5fb35`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/de5fb35bfcf14aa351afb860754b3be20512cd1b) | Add guarded Live viewing motion takeover |  |
| 81 | [`3b98bfa`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3b98bfa05312c75ac10f21fc35ddce52b3c3ddb0) | Allow camera to follow primary actor placement facing |  |
| 83 | [`2fb8276`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2fb827608f9db5af3e805248e37b2ae92ff2297f) | Add camera-front placement for Live takeover |  |
| 84 | [`f0f6f7b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f0f6f7b08007ee3848662827974d7a80a5512cdb) | Align Live VMD camera with motion baseline |  |
| 87 | [`e813097`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e81309771d2b55a2b6fd903cc4819e8262496943) | Add read-only Live depth-of-field metadata probe |  |
| 96 | [`d6d146d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d6d146d97d7a4222dddddbe333fcce49e7c689c2) | Coordinate free camera handoff and inspect Live audio |  |
| 97 | [`61091b1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/61091b181b827cbfbfc86bce4b9ab2fbc60cfbdc) | Integrate Live frame monitoring into takeover panel |  |
| 125 | [`1779dee`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1779dee270ecec995f53ca072dfb24f40a7f6b61) | Restore native projection after Live 16:9 preview |  |
| 135 | [`0b61f87`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0b61f87bca1f035e7fd5b98205ed683a9758e531) | Preserve Live 16:9 during free camera handoff |  |
| 137 | [`483e44d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/483e44de33208a02bb424639da31c9b5df7240e2) | Add scene BGM toggle to stage environment |  |
| 145 | [`af28227`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/af2822704edefeae63d5f7f8e98e6ab9d3f94fc0) | Mute native audio buses during Photography |  |
| 195 | [`7de1fba`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7de1fba8b3bd300eb948c69244ba9e1e398d1055) | Preserve native Live zoom when switching to 16:9 |  |
| 210 | [`75783e2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/75783e29d51c6c5f2cf3a97a8e7c578a22eff7b1) | Enable scene music muting on playback in 4.5.5-web |  |
| 225 | [`678a5ef`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/678a5ef20cde23acea725b73fa26345200f2e043) | Refresh Live 16:9 framing after native render callbacks |  |
| 228 | [`d44bda0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d44bda02077ce4b8e52ed56f77f51c1f6ab89500) | Preserve Live 16:9 framing and restore the native lens |  |
| 229 | [`e6b2808`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e6b28086313e00768d3df67afdccf4a1eb6c33ea) | Remember the Photography scene music default |  |
| 230 | [`dca011e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dca011e5ab0dd5eebce2fdfe037ee3b1b6d77431) | Wire native FOV observation and document the release candidate |  |
| 286 | [`9259843`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/92598434fd3f6bf573e6bb0fdb48516c7ef120d5) | feat(clock): connect recording and playback clock settings to the shared transport |  |

## 舞台、Timeline 道具与 GakuStage（59）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 21 | [`323eb9b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/323eb9b28cce32a6c5c75fd8ca7af91916049cb1) | Release GakuMotion fork 4.1 with automatic scene prop scanning |  |
| 33 | [`324baf1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/324baf11a8255d76fff3f3e1177235693ac32508) | Expose Live timeline props and preserve flare aspect |  |
| 34 | [`6227502`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/62275027b7213a7160e3a15751e3047c02fa2e10) | Expose animated stage batons and bind Paraffin in URP |  |
| 36 | [`02ba7c5`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/02ba7c59315a879d3c945f47988bd394cd016df3) | Release fork 4.3.4 with unified Timeline prop management |  |
| 37 | [`ce3e720`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ce3e72054d39508ca6ec32eccd551356d4ae7a8d) | Release fork 4.3.5 with expandable Timeline prop models |  |
| 38 | [`310bbe3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/310bbe3e46d63260ae3852c750c151ac23dcb2e3) | Release fork 4.3.6 with Timeline prop group visibility |  |
| 42 | [`646f876`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/646f87643d6b511eeea16f08c8ec9e3dff26f915) | Fold stage nodes, cache prop scans and stream placement changes |  |
| 43 | [`b834d97`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b834d97c6a44992f7b95067f9b4b7619fd5c87a8) | Unify stage asset controls and protect moving subtrees |  |
| 46 | [`2eea2df`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2eea2dfc8a3a82e023995e129c68bfa9152d123a) | Add on-demand stage rendering refresh | `a15dc05` 后续撤回此入口，原因是刷新可能清除 Live 特效。 |
| 49 | [`a15dc05`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a15dc0501ee62455095b3b87e454a826081317fe) | Withdraw stage refresh that can clear Live effects | 撤回 `2eea2df` 的按需舞台刷新。 |
| 140 | [`56b7f09`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/56b7f091d9955041d78ad27ea479ff1a1d202230) | Add experimental external stage to Photography |  |
| 142 | [`21b0dc0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/21b0dc067bc44c89036252d336c4738d1cdf0917) | Run photography stage loading and scene BGM control on frame ticks |  |
| 143 | [`e6fe8d6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e6fe8d6ef513d3348d659c69834227dd7cb5fb31) | Load external stage asynchronously and mute photography BGM source |  |
| 150 | [`1c2e508`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1c2e5088e7b445e950c9ed5cf4ba4a65946e33fa) | Load independent external stage additively in Photography |  |
| 151 | [`5e417b9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5e417b99e6c29694919740a77a0dfbbe66c8c004) | Use available renderer visibility API for external stages |  |
| 152 | [`487586d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/487586d0f3ba67de0e41a15f3c07e7e619ee3c53) | Align external stage with photography camera culling |  |
| 153 | [`08b44cb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/08b44cb3fec9c75aa757f1368b57b86ca66d0c1b) | Keep additive stages when camera scene mask is unavailable |  |
| 154 | [`be11a78`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/be11a78e1e2dd54c7eeceefffb877c2c4ee211b8) | Add external stage transport and synchronized doors |  |
| 155 | [`1e3495f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1e3495ff39bd62040a1ade98b0d164c198c09a07) | Drive external stage light colors from the stage clock |  |
| 156 | [`d333fbe`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d333fbe9738a5371564070472feca0a1f4d2279f) | Align external stage height to current photography actor |  |
| 157 | [`f217dba`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f217dba508f117784c1f2154ec2f2ccd36a9abcf) | Add modular external stage props, grading and contact shadows |  |
| 158 | [`32c72b6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/32c72b628f9971e743928da7cb93101d46bd574a) | Align external photography stage and drive prop timing and grading |  |
| 159 | [`3a5e492`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3a5e49258f76a16035acce865dda49d53a6de97c) | Match stage units and restore source travel and ambient tracks |  |
| 160 | [`2f57d97`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2f57d977884852db5d9fcdc8b6e329811af5794f) | Confirm photography framing before hiding native background |  |
| 161 | [`4def328`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4def32812a07ece9026be153fd73af93c460e831) | Add external stage start placement and actor height measurement |  |
| 162 | [`ab4ae7a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ab4ae7a923fe4aa001d2879870ce64fc77562963) | Align external stage actor heading through Motion placement |  |
| 163 | [`4325000`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4325000ff870b537d3ad08e2bbbb9d025e672cb1) | Sync stage prop handoffs and character ambient lighting |  |
| 165 | [`f4dceca`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f4dceca16db4dae26abccb3604b9e0b7a5637e84) | Play Meni ensemble prop cues on the stage timeline |  |
| 166 | [`b7ec401`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b7ec401bd839af4a4f2a1b1b327c7e3b22b58d10) | Default external stage prop previews to song follow |  |
| 167 | [`1f0a553`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1f0a553e5535ca62ff32452418a36525997feb7a) | Use source dog toss track and align crepe grips |  |
| 170 | [`d92434e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d92434e13387ea5c7726b690a27f3e02ebf8b69d) | Extend photography camera range for external stages |  |
| 171 | [`5ecd51a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5ecd51ae81e004435eeb6094375dfb09b5afe579) | Project adjustable contact shadows for the photography roster |  |
| 174 | [`c5840e7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c5840e70a0a2fc6d501796c3e63b5a6d7dbcffaa) | Restore source sky tracks and correct Meni wink side |  |
| 175 | [`3dbaf7b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3dbaf7b8b6c81ff49d192c4d0e8503c58d40870d) | Protect external stage camera close-ups and keep photography Swing connected while scrubbing |  |
| 178 | [`0a5c389`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0a5c389096d6a673098ccc14cc5e2d6204ff789e) | Anchor photography contact shadows below the character |  |
| 179 | [`a32dbb9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a32dbb9fb4b9ae1bcb4b5776b0e914206651920f) | Suppress host photography skybox and smooth stage contact shadow centers |  |
| 180 | [`cf44494`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/cf444946f43bfa1bc4186cd7cbdfe82c2ffa06b3) | Add editable per-prop timelines to photography stages |  |
| 181 | [`ede1da3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ede1da378c0fff6b3e03a8e9817c1caf3ea360c3) | Preview photography prop transforms while editing |  |
| 182 | [`22af271`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/22af271483c8f746bb1a4983f3d41ec33dbb5110) | Bridge adjacent stage prop positions directly between hands |  |
| 183 | [`4c5642c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4c5642c4674b22654ad6eddb366b2c223b588a91) | Hold the right crepe in front of the authored camera |  |
| 184 | [`21545c7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/21545c7bac609e2f4c9a4bb815dcf48a3e3ea1f4) | Refine stage prop presentation and release the photography camera |  |
| 185 | [`6a2bf87`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/6a2bf871bc3273e2a6f4e146a26a11ef369e158f) | Reveal prepared stage props at the grip instead of moving them onscreen |  |
| 186 | [`41df448`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/41df4480feb5a13e8f5a1b993e34d33da39593c0) | Keep stored stage props active below the street |  |
| 192 | [`af8403b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/af8403bb76b2d943dd0312724afca327d9298ebb) | Correct Meni prop presentation and stage foreground crossings |  |
| 193 | [`76bdab0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/76bdab03b4e43c190c21c139ae0b552834f2e44f) | Restore active stage prop binding during cue playback |  |
| 194 | [`f41281e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f41281eddf77e7983eac77b6cf2cc268b63fb95d) | Probe native road shadow reception on an external stage sample |  |
| 196 | [`17e59d5`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/17e59d549bf97c71066c06989a609764b45baf40) | Use native shadow material for Meni stage ground |  |
| 198 | [`d465d6f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d465d6fe3ef39c776a93bda0eba28d8ad86500fb) | Restore authored Meni ground materials |  |
| 199 | [`5d4eaf4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5d4eaf465ab39c06b31efeddb4998b8e6ccb5818) | Keep external stage actor contact shadows at fixed strength |  |
| 200 | [`8eb2199`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8eb2199f8bd00a2451966e465995eef1ff949a7d) | Author external stage prop anchors and movement on the timeline |  |
| 201 | [`e301c57`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e301c573a0912bb2bc30035aa9aa68f6b7fc7db0) | Retain external stage contact shadows during brief sampling gaps |  |
| 203 | [`400e4a9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/400e4a9c48d586c553e816789c1b90f11027bee1) | Keep contact shadow data on failed upload and add a layer toggle |  |
| 204 | [`766a789`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/766a7895e30f2c8b491dd393e2989ef88678edfb) | Add isolated diagnostic toggle for Meni ground overlay |  |
| 205 | [`0b6ca4b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0b6ca4b247b0321b763483b2fdbeb4828a81c8ba) | Keep camera-held stage props in place during camera departure |  |
| 206 | [`7fd45a4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7fd45a4215e101cd7dca1d6715eba62f07ad005b) | Restore photography ensemble playback and add Meni visibility controls | 拆摄影编队恢复与 Meni 专用显示逻辑。 |
| 211 | [`3ff7052`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3ff705206a5c5bd0c88f60cb4db762ca20f12842) | Connect external stage palette and package controls |  |
| 226 | [`ec88583`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ec88583d292f3cef9e6dd8f8f53db44b2f81601f) | Expose photography actor and playback input to GakuStage | dev `3ed483f` 已有 stage-input 和背景所有权基础。 |
| 227 | [`efaf314`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/efaf3141eaf049b91522b6b4e67d982a1131eb1d) | Expose actor rig and attachment samples to GakuStage | 新增 `gakumotion.stage-rig/v1`，可独立审查骨骼与手部道具采样契约。 |
| 250 | [`5acaede`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5acaeded655095bb59e09fad53ba2808629857e7) | feat(camera): publish the Stage render observer through the render boundary | 新增 Stage render observer ABI，与 Camera Authority 是两个契约。 |

## 灯光、原生灯具、Art-Net 与 QLC+（32）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 51 | [`80f184e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/80f184e68836def51c4b4e168e7328c2c6a83b04) | Add reversible fixed actor lighting for Live takeover |  |
| 53 | [`ad59191`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ad59191948daa93ae44faa84766ac1cb7f4c4226) | Make fixed actor lighting softer and adjustable |  |
| 54 | [`3e0cae1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3e0cae1d47610a648589853c0643edc5da9e422e) | Capture native Live actor lighting and collapse facial controls |  |
| 57 | [`c0e12bb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c0e12bb33efe6f3e28886ac7d0a4d5b15ab9f045) | Expose Live flare and depth of field on the stage panel |  |
| 109 | [`5d45fb9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5d45fb921e45896a1ea5023a071a41d700d03b0a) | Customize fixed actor light colors and blend native lighting |  |
| 112 | [`5d49783`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5d49783a9ce3c8ce2ef0e6f0480de9edc2eb46ed) | Expand fixed actor lighting controls |  |
| 113 | [`4390755`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/43907552ce460c1570e74d200cb506f53c28cf02) | Cap manual actor lighting at 1000 percent |  |
| 164 | [`ad47fff`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ad47fff7e59757a324a6c4a78852b46e1bcd92f8) | Guard missing photography camera volume metadata | 摄影灯光路径空值防护，随功能包验证。 |
| 212 | [`ed021f8`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ed021f882194876accd659b2ba97631ce1316040) | Enable fixed actor lighting in Photography |  |
| 214 | [`39035c3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/39035c3be4276950c64273a2c182dcb662b280b9) | Adjust external stage color and actor lighting strengths |  |
| 216 | [`61137b0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/61137b0067f53da98d70cdc528472d3a48cee04b) | Retry photography stage actor lighting after transient failures |  |
| 217 | [`90a5f02`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/90a5f02b25995c4f1de56bc429088ef9d01d4353) | Rebind Meni actor lighting to the rendering photography camera |  |
| 218 | [`74ca7a1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/74ca7a14a1332845c2d36821a8107728fb420f04) | Read photography lighting directly from the camera component |  |
| 219 | [`8812aa1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8812aa1f34a2b2d160f5c4aee6b594ba169c3e8b) | Avoid native type conversion in photography actor lighting |  |
| 220 | [`f19ae0e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f19ae0eae6f8f9635b077887c1e62cae72310370) | Discover attached photography camera lighting without reflection |  |
| 221 | [`1ba9bfb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1ba9bfb62cc8004ed002dfc124874bc2635537f1) | Initialize actor lighting before binding external stage ambient |  |
| 222 | [`d274e22`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d274e2282d87313e3f4cbb0d306730f835b40efa) | Save and reset external stage lighting strengths |  |
| 223 | [`0c70d67`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0c70d679c83d07f008cb66783832b36bae1d09c3) | Place independent strength controls beside each stage slider |  |
| 224 | [`08c6097`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/08c6097ce00c9fdcf3b2858b93d57c6d98ba0d7d) | Discover Live lighting assets from timeline and equipment bindings |  |
| 253 | [`f937b3c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f937b3c4da37cbd35b3d8f96a80e967bfd4fc7a3) | feat(stage): add photography scenes and restorable lighting |  |
| 254 | [`f45961a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f45961a6a582eaabe658e085f013fbeb216b6909) | feat(lighting): integrate native song timelines and paired stages |  |
| 255 | [`4bedd83`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4bedd8393e1f9548c20f878ef445927d70164b58) | feat(lighting): retime native timelines to library BPM |  |
| 256 | [`826d03e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/826d03e6145dfbf39f8f3a60bded336f0e329177) | feat(lighting): compose native rigs, environments, screens and crowds |  |
| 257 | [`11b5388`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/11b5388b599bb24da77419bba2d732cb44c3f569) | feat(lighting): add fixed palettes and custom colors |  |
| 258 | [`b0d9855`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b0d9855f866158e99edaffdf968bcdabed5b8b2e) | fix(lighting): harden native templates and scene recovery | 随 MyuriKanao 原生灯光套件验证场景恢复。 |
| 265 | [`0f0ec4a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0f0ec4aefa3bc53e7e4b4e55fcbfa837cbabf8a7) | feat(stage): receive Art-Net and export QLC+ patches | Art-Net/QLC+ 协议包起点，发送端失联的回收策略需另验。 |
| 266 | [`91d181c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/91d181cbe17e016d62ca9edb6ef5c8bdc8224219) | feat(stage): define native Live fixture overrides |  |
| 267 | [`1cd74f8`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1cd74f82ed07dbc4ca72ebb4ce0400e402ffcd99) | feat(stage): feed fixture overrides into native Live equipment jobs | 向原生 Live 灯具设备 job 写覆盖值。 |
| 282 | [`dfd368a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dfd368a1f970b6855d48286615adf871bb318e99) | feat(stage): expose native lighting and dancer facing in the Web panel |  |
| 303 | [`e143df7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e143df7173a1a9cffd82a23dcd648ac48cd74ed0) | fix(live): share the equipment LateUpdate lease between Art-Net and native lighting | Art-Net 和原生灯光共享设备 LateUpdate hook 的租约。 |
| 304 | [`cf74db5`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/cf74db529e5cdb5e80ab0ba8f5e68eb2828fc0a9) | fix(artnet): accept odd ArtDmx lengths from partial-universe senders | 只在 Art-Net 协议包内有意义。覆盖奇数长度 ArtDmx 输入。 |
| 305 | [`fe92c22`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/fe92c22458af1eb725b2eac1b6ed2bbf30e54df1) | fix(artnet): export takeover channels as HTP so stopping a QLC+ scene releases fixtures | HTP 在收到归零帧时释放。另验断网或发送方无归零就退出。 |

## 原生模拟、表情、脚贴地与实验诊断（60）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 1 | [`7ea0d10`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7ea0d1074e2e5b6e035643f721fbb00fcc574316) | Checkpoint Live costume physics capture on current wind fix |  |
| 2 | [`17a8510`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/17a851047d665f53e3d8f1d30f4721ac9251f7cb) | Preserve native garment pose when releasing fallback physics |  |
| 3 | [`cb36814`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/cb368140aabc5355b8ca14ebc37c7eeb31f0fd21) | Expose native same-source garment input on the roster-safe Live runtime |  |
| 4 | [`52f89fb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/52f89fba781d48bb13d3b65c4cc1cf43149305e4) | Capture follower sleeve skinning around Live formation edits |  |
| 5 | [`738ac82`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/738ac827dcc2e67e2cd41413e7a74f432cd5f0a1) | Observe Live actor binding and frame-zero preview skinning |  |
| 6 | [`bbba78f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/bbba78fab2df1a31785194f3310d864ce9c88a5d) | Capture Live sleeve skinning through a timeline rewind and physics handoff |  |
| 7 | [`e5c4364`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e5c4364418e338425f17a9e7f44d9c7a77821ea4) | Keep game-owned Live secondary physics while native input is pending |  |
| 8 | [`3993378`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/39933784966876efee9bc94c88aceaf2d442c1dd) | Remove temporary sleeve and mesh capture from the normal Live runtime | 清除早期临时袖口和网格抓取，随诊断链看。 |
| 9 | [`c1914f9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c1914f968fbba60c8a7754ad7669d432dccbb195) | Isolate original Live animation inputs during native physics takeover |  |
| 10 | [`82ae9c2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/82ae9c2758e8b3497f5f688774f01f61a66faf78) | Disconnect Live inputs that pass through a zero-weight animation job |  |
| 11 | [`3b6ed6f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3b6ed6fff630c205f9f88ca7172eceb67b1c8953) | Keep Live native physics running when animation isolation is unavailable |  |
| 12 | [`1f8705b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1f8705b65c59f5f5f439703555e36c98b153fdf9) | Verify Live actor input connections when Unity omits port queries |  |
| 13 | [`43a9eaf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/43a9eafb4b5fc63229fa64aca6f12724b4f3b7ab) | Route the Live actor output directly through its own physics job |  |
| 14 | [`7469886`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/746988642679d90ee42a077eeec71f4380765a09) | Resolve Live physics jobs without relying on the playback output path |  |
| 22 | [`7a65d9d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7a65d9d6482a01b4fc0ee6058599cd24dc48b02f) | Build the independent actor graph diagnostic on GakuMotion 4.1 |  |
| 24 | [`8ed1dff`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8ed1dff5e1f147b51d92924b4dab12a81b40d8dc) | Build the independent actor graph experiment on GakuMotion 4.2 |  |
| 64 | [`1075bc6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1075bc64fa5d9bad766590f4465800c5f4f68492) | Expose arm auxiliary mode in advanced motion settings |  |
| 66 | [`5beb8fd`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5beb8fd4d685fba6ed95254c09003f2d9c493951) | Add one-shot wrist pose diagnostics |  |
| 68 | [`5b31613`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5b3161317077e1d59b50bfb23703170c5cbe10ea) | Add opt-in wrist twist redistribution experiment |  |
| 70 | [`0d2ff55`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0d2ff5536f813e71a851364057aea03fa584d1ea) | Show wrist diagnostic capture status |  |
| 72 | [`4dadef6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4dadef6c106d900a3020925255904d65390b8bea) | Show repeated wrist captures and allow reverse twist comparison |  |
| 75 | [`2e8c9a5`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2e8c9a527e1c043fc9622ace962b05ad2d2a6cb8) | Add fixed forearm axis correction experiment |  |
| 76 | [`ecae34c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ecae34c247fb7726b3bcede14bd0cdafcd651423) | Lock and persist default forearm axis correction |  |
| 78 | [`271931c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/271931c7fa60d5154fd43fa39c50246860d11698) | Add independent forearm calibration for ensemble actors |  |
| 94 | [`1c82a88`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1c82a883366a93b4e0dc78a5f9a4e54279c84e96) | Add standalone Live frame monitor plugin |  |
| 95 | [`25ec92e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/25ec92ee62bfd61e4d91e83413ec366804411b32) | Include standalone physics bridge companion source | 把独立 GakuBurstBridge 工程 vendoring 进 Motion。应在已有独立仓库对齐。 |
| 114 | [`3130edf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3130edf16d1c9fd429fe6b4c409a4550fedca660) | Stop Live secondary physics on transport pause |  |
| 117 | [`f2a076c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f2a076c0e1ea922b7ca92096aaf4ed40ff730309) | Align Live render pose with native Swing input |  |
| 118 | [`57bc374`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/57bc3740cd64111bcb13637c33cb3f4e26570b8d) | Record bounded native secondary pose diagnostics |  |
| 119 | [`a339691`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a3396912f3e03c6f56dcac0f5e397b8437b20f97) | Trigger bounded physics recording from Web Live diagnostics |  |
| 120 | [`471000c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/471000ce83a93e829cc9c9e2840eb21d2ca35b93) | Verify unbound Live actor graphs during single-target playback |  |
| 121 | [`ccc7cf8`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ccc7cf8d5367ef696759cbe306ab28a193024e85) | Trace repeated native Swing visits for one input packet |  |
| 122 | [`19007ca`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/19007ca442d450316aaeef1747a8e5fda25853c0) | Isolate native Swing from the spawned actor dual-job graph |  |
| 123 | [`19e2af8`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/19e2af8dae00e964f05c4338e2091fb9f3804bda) | Trace head and secondary parent rotations at actor update |  |
| 124 | [`51bab30`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/51bab301bc529c939e1cd93f8b79edf282b77b97) | Sample left front hair directly after native Swing |  |
| 126 | [`7c6314d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7c6314d2838cf5d1dbdea0f7074aab572276c42c) | Trace targeted native Swing bone state around solve |  |
| 127 | [`9d570b3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9d570b32fa0cdeb74ddfb0698a0c626840df7455) | Report and validate two native Swing state samples |  |
| 128 | [`b38b23d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b38b23d75b5f3402e48dc74713084fb0317667c4) | Capture partial native Swing state using game field types |  |
| 129 | [`681f07f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/681f07f28f628ea8551c80a91f81408b7e9a0714) | Preview stabilized native Swing poses and record render diagnostics |  |
| 130 | [`03ace88`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/03ace885b6b373a3a00da12aad774c7685dafd9e) | Pair native Swing preview with the Live camera render end |  |
| 131 | [`cf1ffff`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/cf1ffffea94e3148e4677337d9fbc1d4f4c899d4) | Smooth bound hair and garment Swing rotations across render frames |  |
| 133 | [`26a2f31`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/26a2f31180cfb9db00d5af639dc5a3a91aa779cd) | Record native Swing stream inputs alongside bone state |  |
| 134 | [`7dacef7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7dacef7270b854574f8d73cfaa658f8bdfba6d40) | Capture resolved Swing inputs across Live costumes |  |
| 136 | [`1c72c86`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1c72c8681f99d059cc25f98756618876105de753) | Trace native Swing dynamic bone checkpoints |  |
| 139 | [`333e7fb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/333e7fba99c9591415653bebb8b959f2c590be21) | Limit long-frame pose catch-up during native Live playback | Native Live 姿势追帧上限会影响动作、表情与音频采样关系。 |
| 141 | [`105f159`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/105f159da0184d49a3c8492eea7cb93201247371) | Soften abrupt head and neck turns before native Swing |  |
| 144 | [`effea26`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/effea2627f490278d2dc1698cc5c9eef1eca6044) | Filter external forces in taken-over native Swing jobs | fork 文档记载两个 Live 场景的视觉复测。与渲染平滑及长帧追帧分开验收。 |
| 148 | [`496ea14`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/496ea14d8b8e93235672b0f7681d67290479529b) | Filter scene forces for Photography native Swing |  |
| 168 | [`753667e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/753667e824546689eb47e71ef75cff0b044e4de3) | Hold garment pose while photography transport is paused |  |
| 169 | [`0ad8bf3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0ad8bf3c5bb519ac9f9e893261d4ff16ef0ae403) | Reuse native Swing render stabilization in photography |  |
| 172 | [`0543012`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/054301293c12a384b978d1733cc48f193ab5642f) | Hold photography garment bones during rendering |  |
| 173 | [`df411e2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/df411e24bdc28b74a6264fff4ed720ad67f77b50) | Use native-only photography physics and stabilize prop placement |  |
| 176 | [`b2d3e8d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b2d3e8d250f426e532c9f72fe164e610a4bd021f) | Restore original photography Swing startup and trace authored camera placement |  |
| 177 | [`51070ec`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/51070ecda554ecfc10ffc534d91323393ec50909) | Keep native scene force filtering active in photography |  |
| 261 | [`ffac6ac`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ffac6acc5ba842b7ac721633be57cc0f9537687c) | feat(face): feed authored morphs through native facial processing | 原生面部管线默认关闭。与当前 KRNH、VMD morph 和口型所有权做对照。 |
| 263 | [`3c2d507`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3c2d507a455bf351cbb5f0c6b3d08db08886d948) | feat(physics): use the native Quartz and waist correction paths | 原生 Quartz 辅助路径默认关闭。与 `46665a1` 分析共同的 Live/摄影后端策略。 |
| 269 | [`90f0d05`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/90f0d050f3c2e92cb8f36815343774e7d6307f35) | feat(motion): add analytic foot grounding solver | 脚贴地解析解，随求值接入与根位置改动评估。 |
| 270 | [`9149bdb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9149bdb2127d5b888c30bdc007c763a6bfcb02d7) | feat(motion): ground VMD legs before waist and physics updates | 在腰部与物理前执行脚贴地。默认启用影响普通 VMD 播放。 |
| 271 | [`8723a8e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8723a8ef89dd439e23f579c87d80fe4e9d436ea6) | fix(motion): anchor VMD clips to the actor soles | 改变 VMD 根位置参考，需对照 dev 的 `0.080` 配准和 opt-in sole IK。 |
| 295 | [`46665a1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/46665a1e99ac5fd00b11b8b7b4d0770ca50b4236) | fix(physics): apply the same backend policy to Photography actors | 与 `3c2d507` 同审，检查摄影切换场景与暂停时的后端恢复。 |

## 合并、runtime 适配与测试恢复（46）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 25 | [`9042cb2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9042cb295b71218c47f1798818492e2de9544127) | Integrate upstream GakuMotion main with fork 4.2.1 | 上游同步与 fork 兼容，检查最终差异。 |
| 27 | [`fc865ec`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/fc865eca8a28d81ccdc7f59eaa1314a07156ca76) | Release fork 4.3 with upstream integration and native panel compatibility |  |
| 28 | [`fb92c6d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/fb92c6d986351cf28c99127a2981a9d7b4d8e686) | Integrate upstream dev Web panel with the 4.3 fork |  |
| 30 | [`e94b027`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e94b0272a7efdc320c16026053a9c6600cab5105) | Restore fork placement, diagnostics and props in the Web panel |  |
| 35 | [`2676a58`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2676a5807cdd8413f04d6d24ed48a9bd3e8f45a8) | Merge fork 4.3.3 into the Web panel and expose Timeline props | 合并提交。 |
| 39 | [`09cc7e2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/09cc7e24a9406c1f973ae00ce078e11ff1774061) | Merge 4.3.6 and release Web asset management at 0.2.0 | 合并提交。 |
| 40 | [`2463c8c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2463c8cbc26e7269206afb0fed77b9816cae262d) | Accept fork native snapshots without legacy ensemble state |  |
| 85 | [`741efe9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/741efe9495250a7024a46cc1f38e279d1bc794c3) | Merge Live camera alignment with formation controls | 合并提交。 |
| 88 | [`b0da09a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/b0da09aee01d2a90236d0464aef16efbcbfd4336) | Merge commit 'e81309771d2b55a2b6fd903cc4819e8262496943' into codex/gakumotion-sync-prep | 合并提交。 |
| 107 | [`36f6725`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/36f67252e2b66a6d0513dbfffe0dcc4f4b512475) | Sync GakuMotion fork 4.1 and reorganize documentation |  |
| 108 | [`a61daad`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a61daada424aef942bf3e8d74aff2dd38856aec8) | Merge fork main and sync GakuMotion 4.3.16 Web | 合并提交。 |
| 138 | [`340581c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/340581ceb0ed8af90c56b3fb3be504863dc885c0) | Merge GakuMotion 4.3.43 Web into main | 合并提交。 |
| 149 | [`a7b5777`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a7b577726f7e45b2ec1f5212769afbaefc300e8a) | Merge GakuMotion 4.3.51 Web into main | 合并提交。 |
| 187 | [`fe4b484`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/fe4b484ec38d4644c712e63e2f05754be4f88ce5) | Merge GakuMotion 4.3.88 Web into main | 合并提交。 |
| 197 | [`8bdbf94`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8bdbf9483fca8e6b7a637ddf89b02c0609b56617) | Connect local Motion to recording, screenshot and audio services |  |
| 202 | [`1eac38c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1eac38c7b4b165cdcaf452e6b344a6466529f275) | Combine prop timeline editor with contact shadow retention | 合并道具 Timeline 与接触阴影保留两条历史。 |
| 207 | [`359ec9b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/359ec9b88004c81f04a8aeb46b477683043ea5f6) | Publish GakuMotion fork 4.5.4 Web | fork 发布合并。 |
| 234 | [`ed56dbb`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ed56dbbffbf2e20b3a6dcaacf376b10557381fb0) | Merge pull request #4: publish the actor release service | 合并提交。 |
| 235 | [`824d0bf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/824d0bf1726d90803c545b3b2794fd0b78a65b65) | chore(sdk): vendor GakuLoader-API 0.1.0 camera headers |  |
| 237 | [`c19fed4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c19fed493afabc2fad64968dab4720f941f0de7f) | Merge pull request #3: integrate Camera Authority | 合并提交。 |
| 249 | [`cb99240`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/cb992405f11fba9f5c642e8eaf9435f4a8d9e94b) | merge(web): integrate crested panel shell and SDK with the 54yq runtime | 合并提交。 |
| 252 | [`989ec5e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/989ec5eb27a9acdee726335a7df944cfcd7e3443) | fix(tests): restore offline regression tests |  |
| 260 | [`483a4d0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/483a4d006b59bb8ef12c162d4ed3b009552da412) | merge(stage): integrate MyuriKanao Live lighting and actor facing | 合并提交。 |
| 262 | [`7d63ca1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7d63ca16b5fc31ba15e6c5476d86fd2c6f7ce4fe) | Merge branch 'native/face' into native/integration | 合并提交。 |
| 264 | [`4715a9f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4715a9fff96a3cbae26992c43c620a621bf794fc) | Merge branch 'native/body-correction' into native/integration | 合并提交。 |
| 268 | [`d8af939`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d8af93969ecbfcad1660200808261aada49518e2) | Merge branch 'native/live-equipment' into native/integration | 合并提交。 |
| 272 | [`60076f7`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/60076f74fa1eeeaa1c144064d689b0e51bc09662) | Merge branch 'native/foot-ground-ik' into native/integration | 合并提交。 |
| 273 | [`497eff6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/497eff6ae192eda992cd95e266be04d251d948f2) | merge(runtime): integrate Q2 native jobs and F2 sole grounding | 合并提交。 |
| 275 | [`8444074`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/844407465fef8a11f3c7453cb6a141c76d2b9a61) | feat(control): restore scene-node leases, grouped library metadata, and Control v0 |  |
| 276 | [`68c1869`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/68c18693ceef791de68d114f51d9694a7f120f8d) | feat(control): adapt Control v1 to the shared actor and ensemble runtime | 适配 fork 的 Control v1。dev 已有 `773883c`，另查客户端结构大小兼容。 |
| 277 | [`46670a1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/46670a149f8365da545bfe56dca75c5fe3d2cbd4) | feat(diagnostics): publish Diagnostics v1 and register AutoTools | 适配 fork 的 Diagnostics v1。dev 已有 `773883c`。 |
| 278 | [`da4976f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/da4976fbb497c0eab9b49e3d35914cd86b79f156) | feat(studio): wire lighting and video leases and restore face identity probes |  |
| 279 | [`4314b4e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/4314b4e56876520b0cca4d397a13e9a4145ae4a4) | feat(import): restore grouped NativeAOT tracks and extended mouth sources |  |
| 283 | [`93747b5`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/93747b5abfeb12ab43c54da4303db84dffcc13d2) | refactor(runtime): split the merged plugin callbacks into native modules | 集成后的回调重新拆分，与现有 dev 模块化实现不同。 |
| 291 | [`c7904c0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c7904c05aabcc7519cf4dc699b39bf76b40da152) | fix(runtime): preserve native defaults and align existing regression fixtures |  |
| 293 | [`f0e0c94`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f0e0c94ee0890728538333a7cc58ec81b9ef16c8) | fix(audio): persist the merged native sound effects preference |  |
| 294 | [`86a245c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/86a245ce28baa09b507a501bc1377ad90a608cc3) | style(merge): remove trailing whitespace from integrated files |  |
| 296 | [`2fd858a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2fd858af3f4ce48cfb2dbfc85b4daabe7e8eb325) | fix(web): restore 54yq heading field and pending scrub after the fork merge | 只抽取异步 seek 等待期间保留用户拖动值的改动。朝向与旧编队组件删除另审。 |
| 297 | [`e623586`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e6235860224c8d4ecfb25e48cac497ef074d87c0) | fix(merge): restore crested changes the fork merge reverted | 恢复 fork 合并覆盖的 dev 文件。 |
| 298 | [`16f2b68`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/16f2b6875b60d0cddf8b4b1b69b0a7f742a4d31e) | chore(merge): drop crested split modules the merged runtime does not use | 移除 38 个上游拆分模块，以 fork 的活动 runtime 为基准。 |
| 299 | [`1acf26e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/1acf26ed4322c4c154111e31a6aeaa81a9b98aae) | fix(tests): restore the C# import include the fork merge dropped |  |
| 300 | [`f5a0ef3`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f5a0ef36758d5da72d59ae89e6db2a859d6b2517) | fix(merge): port crested waist/edit guards; align MyuriKanao yaw tests | 恢复腰部与播放中编辑保护。测试同时迁就 fork 的朝向定义。 |
| 301 | [`27463fa`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/27463faf693b4f1aec94d67168d3a633831b01f2) | fix(tests): pass KineTexture to the stage-load runtime test |  |
| 302 | [`314e0a0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/314e0a076b20df2781871574cc04710985ecf56d) | fix(gui): keep the legacy developer page on the merged GuiContext |  |
| 306 | [`118d34d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/118d34d494862fc5d148c9ffa3b89387fd811e2e) | Merge crested-ezios main into the integration branch | 当前 main 的祖先关系。合并提交相对第一父提交的树相同。 |
| 307 | [`dc84c72`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dc84c72ac4f3c2d8771697670f8f115ad6493c55) | fix(build): restore the stage-load contract compile arguments | 修 stage-load 编译参数。整套 Contracts 仍有独立的 actor visibility 夹具问题。 |

## 上游已有或行为重叠（29）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 26 | [`6366c95`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/6366c95a3d371dc4762a4e43830e0d995b2ef5a9) | feat(facial): add runtime mouth source restoration and published mouth fit | 上游 `4f7ac61` 已有相应口型来源恢复与拟合。 |
| 50 | [`e7f89fc`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e7f89fc75f7c0fa677470a50411bef79b1b08d21) | Add first-frame preview to playback bar | 上游 PR #16（`ce14b4a`）。 |
| 55 | [`85e8b1d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/85e8b1d25e1ae52d4d25012fb75913ac22229901) | Swap occupied follower roles without losing slot motions | dev 已按角色身份换位，动作来源、偏移和朝向留在槽位。 |
| 56 | [`a7a80a0`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a7a80a00972b2c13a0991f749ca1b417c838388f) | Restore idle blinking for Live motions without eye tracks | 上游 PR #15（`8eeb1b3`）。 |
| 58 | [`f8aa1ad`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f8aa1ad57b5cf8d59d317a3395b452d3cc165704) | Add VMD camera range scaling | 上游 `8771492` 已有 VMD 相机范围缩放。 |
| 59 | [`9e3fe8d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9e3fe8dedcf2e32827679a77fa6270825b8e95e9) | Make auxiliary bone model invariant to quaternion sign | 上游 `82feb86` 已有四元数符号不变性。 |
| 90 | [`398119c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/398119cba9452e4d8d2aecec7648438116ab0e25) | Support baked D-leg motion tracks | 上游 PR #10（`c5284b6`）已覆盖 D-leg 导入。 |
| 91 | [`c3de592`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c3de592b2d484d4e7fcab61c0c1f5d14ce88dd5d) | Preserve densely baked FK legs with neutral IK | 上游 PR #10（`c5284b6`）已覆盖相关的烘焙腿与中立 IK。 |
| 98 | [`d0c6e08`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d0c6e08d56a27cad5ac35cdf839334f1da4361cc) | Integrate upstream PR 13 native sound-effect mute switch | 上游 PR #13 及 dev `54e9e34` / `1ff2430`。 |
| 188 | [`7aba0af`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7aba0afc0bc33fed7f0300a67fc06214996437a3) | Port upstream actor labels and bump GakuMotion base to 0.2.1 | 提交说明标记移植自上游 `d63db6c`。 |
| 189 | [`3d33cbe`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3d33cbe0e415ccb60a39d225df8bc240ba13e156) | Reuse motion metadata and bump GakuMotion base to 0.2.2 | 提交说明标记移植自上游 `39be177` 的元数据复用。 |
| 190 | [`d135ce2`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/d135ce26d37ed6166aa5d5a75a1d006a6a84ac58) | Allow reading Windows JSON during atomic file replacement | 原子替换共享行为在 dev 已有。PR 最终 JSON reader 少了 dev 的共享冲突重试和大小上限。 |
| 231 | [`55f421d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/55f421d2cd1637b0d79270c4b81200b23b5a7c75) | fix(idol): track poseApplied for rest-pose restoration without defensive mute | dev 已有 `poseApplied` 保护。比较退出时还原时机。 |
| 232 | [`0a8f54d`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/0a8f54dc5c7681e0fb6c8624cc06c57beaad9501) | fix(photography,abi): release departed actor physics before roster publish and guard MotionTick ABI | dev `728b5bf` 已有退场清理及 pre-release 相关保护。 |
| 233 | [`5145763`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/51457637e1df4ff46f5605e7903ede674c1eee14) | feat(abi): publish gakumotion.actor-release/v1 pre-release service | dev `728b5bf` 发布同名 `gakumotion.actor-release/v1`。 |
| 236 | [`324908a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/324908aa0472c5d411e2852dde29f5519c6e6175) | feat(camera): integrate GakuLoader-API Camera Authority provider | dev `9958524` 已接 Camera Authority。 |
| 239 | [`96ae536`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/96ae5368d378c337ec485b1465bcad1d42751dfa) | fix(audio): handle off/flat bypass preset parity in UI and plugin client | 同一 SHA 已在当前上游 dev 历史。 |
| 240 | [`312d95a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/312d95aad843ed1bb1aadf13fa471ce3c5b844f1) | fix(stage,camera): disable occlusion culling whenever camera is owned or background hidden | 同一 SHA 已在当前上游 dev 历史。 |
| 241 | [`6cd8900`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/6cd89009f00a6431af819ead262f7ab4a04f717e) | fix(audio): hide surround_3d/pure_acg mock presets and fallback deprecated persisted presets | 同一 SHA 已在当前上游 dev 历史。 |
| 242 | [`889e452`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/889e45210b30a8fb990685250d0fe00388a2de40) | fix(formation): keep VMD camera anchored to slot 0 and clear solo bridge on ensemble entry | 同一 SHA 已在当前上游 dev 历史。 |
| 243 | [`773883c`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/773883c4af27fe8d01011795e66cc07f3b6b53ff) | feat(control,autotools): add Control API v1, Diagnostics v1, and decouple GkAutoToolsAdapter with UI-semantic tools | 同一 SHA 已在当前上游 dev 历史。 |
| 244 | [`38c18bd`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/38c18bddc95f87a555f22e98a6a8e41898c86ec9) | docs(autotools,control): add self-maintained MCP_TOOLS manual and sync docs index | 同一 SHA 已在当前上游 dev 历史。 |
| 245 | [`ff6ddc6`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ff6ddc68cb1117083d19971698d8589ac9f8ba92) | chore(market): add gakuloader-plugin.json marketplace manifest | 同一 SHA 已在当前上游 dev 历史。 |
| 246 | [`a92e87f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a92e87fffbeff615fadf3040612794411cbfe522) | feat(ui,metadata): convert precision controls to dropdown menu, simplify audio presets, and fix attribution | 同一 SHA 已在当前上游 dev 历史。 |
| 247 | [`66ecb2f`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/66ecb2ffb740d2212497d01155d3714c3eba1534) | feat(ui,i18n,clock): add DESIGN.md, 4-language UI localization, row shadows, and auto clock mode | 同一 SHA 已在当前上游 dev 历史。 |
| 248 | [`728b5bf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/728b5bfd841f74df40acd5fa6bd564e42dc9c405) | fix(ensemble,physics): add actor pre-release ABI, photography departure cleanup, and preserve surviving placement | 同一 SHA 已在当前上游 dev 历史。 |
| 251 | [`2050d32`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2050d328dcf3b16a2ccc1a2a5491864f5bc99932) | chore(market): carry the upstream main marketplace manifest | 提交说明标记移植自目标 main `a1ca5b6` 的 marketplace manifest。 |
| 288 | [`e9d2af1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/e9d2af1fd55698ed38d0d3b75891a914409b0a4d) | fix(import): report the actual committed track for duplicate-title imports | dev 已由实际落盘目录解析导入结果并回传 `importedKey`。适合加同名导入回归。 |
| 289 | [`7d011f9`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/7d011f9dd1db020d0683a86c55b697a42235b78c) | fix(formation): support swapping occupied actors across group slots | dev 已有按角色身份换位。比较主槽/已占位/演员离场用例。 |

## fork 版本、文档与发布（20）

| 序号 | SHA | 原提交标题 | 审查备注 |
| ---: | --- | --- | --- |
| 19 | [`f420127`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/f42012742e2872a1e372ac54c62d28ba15a8eaca) | Version the GakuMotion fork as 4.0 |  |
| 20 | [`48142bf`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/48142bf508e109c9f855dbfad834580ce168d8ff) | Document GakuMotion fork version maintenance |  |
| 48 | [`dba46aa`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/dba46aae3df09296cd0f5154181dc96ef3ecdc1f) | Bump GakuMotion Web fork version to 4.3.7 |  |
| 92 | [`5ba5588`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/5ba5588176e7726485267ca2873df521ebf0e1f3) | Document baked leg motion import handling |  |
| 99 | [`6bed5f1`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/6bed5f1dbfd725c61c72234114967f4155c1f04d) | docs: focus README on fork features and upstream differences |  |
| 100 | [`ab0859b`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ab0859b360b97af3b3b63d72bccb42a485ca21fd) | docs: record README updates for future feature uploads |  |
| 101 | [`fde0994`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/fde0994ada0980fd0c91ff5268c66f74fade8784) | docs: credit fork contributions merged and proposed upstream |  |
| 102 | [`8e4deff`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/8e4deff222fde8fa42c78303e6f1a05db688ae55) | docs: simplify upstream contribution introduction |  |
| 103 | [`63ec9ff`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/63ec9ffdef2836f01c8abfe5bd92867af4b23e27) | docs: link feature PRs and Bilibili demos |  |
| 104 | [`796eec4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/796eec4ed13736ed132fbd62a8d315d7466777b7) | docs: clarify demo videos also include basic fixes |  |
| 105 | [`c56534e`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/c56534e7daf9679323c287cfca301a3469c6ed4f) | docs: reorganize README around core capabilities and fork extensions |  |
| 106 | [`a27b5ec`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a27b5ec1ffae9932fda90e5cc194b03730b6d9de) | docs: preserve agreed README structure for future updates |  |
| 115 | [`bea7342`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/bea73427534207000adffe37bc05bd607070e116) | Build GakuMotion 4.3.23-web |  |
| 146 | [`a1275c4`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/a1275c45c10e1a4f1c4c51984e0310cb2c55f161) | Record Live Swing fix and runtime retest criteria |  |
| 147 | [`9b6fa32`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9b6fa32458b5200591ff738ac3c1f7c2adb45dac) | Require a treatment proposal when runtime diagnosis stalls |  |
| 208 | [`ac7cf7a`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ac7cf7a45e9552cba7786998d20539dc8d96fbea) | Document experimental stage source and existing release scope |  |
| 209 | [`2a12b55`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/2a12b558b93f31850836db6883dff346f85150ca) | Credit merged idle blink contribution in README |  |
| 213 | [`3bfe491`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/3bfe491efe2bfc6dc3d178caacf35da9169f0d7f) | Prepare GakuMotion 4.6.1 Web local build |  |
| 215 | [`9e6f812`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/9e6f812a850e4476b04959ac49aff444e35d52d5) | Prepare GakuMotion 4.6.2 Web local build |  |
| 238 | [`ed86b99`](https://github.com/crested-ezios/GakuMotion/pull/18/commits/ed86b9990f3826708bc54600ca479c8960c06202) | Release GakuMotion 4.6.22-web |  |
