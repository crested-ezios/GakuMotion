# Live 原生舞台设备（实验）

支持已加载的 Live 中的摇头灯、染色灯、普通灯和虚拟激光。游戏继续评估设备时间轴和 BPM，GakuMotion 在原生设备任务开始前提交有覆盖的字段。离开 Live 后，设备编号与覆盖参数随当前舞台会话一起失效。

## 启用与 QLC+ 配置

在 `control.json` 同目录创建 `live_equipment.json`，重启游戏后进入 Live。`enabled` 默认为 `false`，`artnet` 和 `export_on_load` 也需要分别启用。

```json
{
  "enabled": true,
  "artnet": true,
  "bind_ipv4": "127.0.0.1",
  "destination_ipv4": "127.0.0.1",
  "first_universe": 0,
  "export_on_load": true
}
```

- `bind_ipv4` 是接收端的本机 IPv4，UDP 端口为 6454。远程灯控台使用能访问的游戏主机地址，`destination_ipv4` 填写灯控台向游戏发送数据时使用的目标地址。
- 导出目录是配置目录下的 `live-equipment/`。先将 `GakuMotion-*.qxf` 安装到 QLC+ 4.x 的用户灯具目录，再打开 `GakuMotion-Live.qxw`。工作区按当前舞台更新。使用 QLC+ 的 **Inputs/Outputs** 页面检查发送网卡与 Art-Net 目标。
- `first_universe` 是第一个 Art-Net Port-Address。灯具按照 receiver 列表顺序，使用每灯 5、10、14 或 15 个通道。地址使用 1–512 的 DMX 通道号，灯具始终完整地分配到同一个 universe。最后一个 universe 专用于总亮度和全局接管。
- 灯具的 `Control` 通道从 128 开始接管。降到 127 或以下时使用时间轴。全局接管通道开启后，所有收到完整通道组的灯具接管。总亮度在首次收到完整控制组前默认 100%。
- Pan 和 Tilt 的 16 位中点为 32768，范围为 ±180°。激光 Roll 的中点为 128。参考角取自该舞台首次发现时的灯具 pivots。
- 接收端处理 ArtPoll、ArtPollReply、ArtDmx 和 ArtSync。每个 universe 使用最后接受的数据。发送端断开时保持最后的数据，直到收到释放命令、接收端停止或 Live 退出。

## 插件与界面接口

通过 GakuLoader 查询 `gakumotion.live-equipment/v1`，见 [服务头文件](../include/GakuMotionLiveEquipment.h)。`getState` 提供会话 generation 和灯具数量，`readFixture` 返回灯具的游戏 ID、类型、字段掩码和 Art-Net 地址。`setFixture` 替换该 ID 的手动字段。对已设置的字段手动控制优先于 Art-Net，其余字段继续由 Art-Net 或时间轴提供。空字段掩码释放手动控制。接口提供值副本，可从界面线程使用。

`requestQlcExport` 将当前 generation 的导出请求排到下一次主线程 tick，结果写入日志。手动接管和工作区导出只需要启用 `enabled`。如果监听失败，日志记录绑定地址，手动接管仍可用。如果 Port-Address 无法装下当前舞台，设备列表和手动接管仍可用，Art-Net 与导出进入不可用状态。

## 运行时与版本校验

Live 绑定采用 MyuriKanao 原生 Live composition 和 54yq 的 `08c6097` 所使用的精确 director 与设备 receiver 元数据。运行时从当前 `CampusLiveTimelineController` 确认控制器和 receiver，同时校验有效图及时间轴资源。遇到多个候选或者共享设备编号时，仅对可唯一确认的 Live 舞台和灯具提供接口。

DMM 2026-11-08 dump 的 `LiveEquipmentController.InitializeArray` 创建 448 项 `AnimationData`，`LiveEquipmentTrackBehaviour.PrepareFrame` 以 `0x80` 为步长初始化设备项。`LiveEquipmentController.LateUpdate` 调度 `LiveEquipmentStreamJob` 与 receiver 的依赖任务，在 `JobHandle.CompleteAll` 后调用设备处理。插件在该回调前写入临时设备数据，在返回后恢复原数据。`LiveEquipmentStreamJobUtility.ConvertLight` 和 `ConvertLaser` 负责把 `UseFlags` 及数据转换为原生设备输入。

运行时按 IL2CPP 元数据校验类型、字段、步长、数组长度和枚举值。客户端改变布局或入口符号时，插件记录能力缺失并继续原生流程。此实验功能需要 Windows 下验证同一帧消费、暂停时释放、切换 Live 和舞台、照片保护、灯具面板对照以及 QLC+ 输出。
