# Actor Roster API v1

`gakumotion.actor-roster/v1` 是 GakuLoader 进程内服务，公开头为
[GakuMotionActorRoster.h](../include/GakuMotionActorRoster.h)。既有的
`gakumotion.actor/v1`（`getSelected`）保持原布局与语义，继续只返回当前选中角色。

伴生插件（例如按角色分配独立补光的灯光插件）需要知道场景里**每个**已识别角色是谁，
才能给面板标上正确姓名，并把自己的状态绑定到对应演员。本服务只复制运行时已经维护好的
角色名单快照，不新增扫描、不改变选中目标、不写入任何 Unity 对象。

## 调用方式

通过宿主 `queryService` 查询服务名，版本 `1`，并校验返回表的版本、大小与函数指针。

1. `getState(sizeof(State), &state)` 取得 `rosterEpoch`、`count` 与 `selectedToken`。
2. 用该 `rosterEpoch` 逐条调用 `getEntry(epoch, index, sizeof(Entry), &entry)`，`index` 从 0 到 `count - 1`。

读取可在任意线程执行：实现只复制同步快照，绝不调用 Unity，也不跨边界传递托管对象或指针。

## 标识语义

| 字段 | 含义 |
| --- | --- |
| `rosterEpoch` | 名单修订号。条目增删或身份替换时递增；仅搜索顺序变化不递增。 |
| `actorToken` | GakuMotion 内部稳定令牌，只在同一 `rosterEpoch` 内有效，与 Unity 身份无关。 |
| `instanceId` | 演员组件的原生实例句柄，与 Web 面板发布的 `actorInstanceId` 同源，供伴生插件与自己的组件句柄做关联。 |
| `selectedToken` | 当前选中目标的令牌，`0` 表示没有选中目标。 |

`instanceId` **不是指针**：演员卸载后 Unity 可能复用该数值，因此它只在读取时的
`rosterEpoch` 内可信。跨场景、跨名单修订或重新进场后必须重新读取，不能缓存复用。
它与 `gakumotion.actor-release/v1` 接受的 `actorInstanceId` 是同一个原生句柄，
因此需要"销毁前释放绑定"的插件可以直接用名单里的值去调用该服务。

`character` 为角色代号（如 `hski`），`displayName` 为面板使用的显示名（优先玩家预设名，
其次角色名表），`shortName` 为卡片短名。字符串均为 UTF-8，未识别角色可能为空。

## 生命周期

| 事件 | 行为 |
| --- | --- |
| 演员进场 | 名单新增条目，`count` 与 `rosterEpoch` 变化 |
| Unity 搜索顺序变化 | 条目按令牌排序，`rosterEpoch` 不变，`actorToken`/`instanceId` 不变 |
| 演员离场 | 条目移除，`rosterEpoch` 递增；旧 epoch 的条目读取全部失败 |
| 同位置替换 | 实例句柄变化即分配新令牌，避免把新演员当作旧演员 |
| 切换选中目标 | 仅影响 `selectedToken`，不改变条目与 `rosterEpoch` |
| 切换场景 | 名单清空并递增 `rosterEpoch` |
| 插件关闭 | 读取返回 `GAKU_E_UNAVAILABLE`，输出保持不变 |

消费者应在 `getEntry` 返回 `GAKU_E_UNAVAILABLE` 时视为名单已过期：重新 `getState`，
按新 epoch 重新遍历，而不是沿用旧条目。

## 失败语义

| 返回 | 含义 |
| --- | --- |
| `GAKU_OK` | 快照已复制。 |
| `GAKU_E_UNAVAILABLE` | 运行时未就绪、已关闭，或传入的 `rosterEpoch` 已过期。 |
| `GAKU_E_SIZE` | `outputSize` 与服务端结构大小不一致，或字符串超出条目容量。 |
| `GAKU_E_INVALID_ARGUMENT` | 输出为空指针，或 `index` 超出 `count`。 |
| `GAKU_E_INTERNAL` | 未预期异常；调用方可重试。 |

所有失败路径都不会部分写入输出，调用方的缓冲区保持原样。

## 与角色选中服务的关系

`gakumotion.actor/v1` 的 `getSelected` 继续用于“当前主控角色”的身份与脸部快照；
本服务用于“名单与关联”。两者共用同一份运行时名单与同一个 `rosterEpoch`，
因此 `getSelected` 返回的 `actorToken` 可以直接在本服务的条目中定位。
