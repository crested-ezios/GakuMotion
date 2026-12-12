**简体中文** | [English](README.en.md) | [日本語](README.ja.md)

# GakuMotion 文档

首次使用从安装与使用指南开始。

## 使用与开发

| 需要完成的事 | 文档 |
| --- | --- |
| 了解项目与功能 | [项目首页](../README.md) |
| 安装、更新与确认文件位置 | [安装指南](INSTALLATION.md) |
| 导入动作、管理曲库、播放和设置镜头 | [使用指南](USAGE.md) |
| 排查面板不可用、导入或播放问题 | [常见问题](TROUBLESHOOTING.md) |
| 准备工具链与查看当前构建入口 | [构建指南](../BUILD_NOTES.md) |
| 理解宿主、导入器、运行时与共享核心 | [架构](ARCHITECTURE.md) |
| 了解 WebView2 前端与桥接协议 | [Web Panel 桥接](WEB_PANEL_BRIDGE.md)、[前端协议](../frontend/docs/motion-bridge-protocol.md)、[前端实现清单](../frontend/docs/motion-ui-implementation.md) |
| 对接进程内控制契约与自动化工具 | [Control API v1](CONTROL_API_V1.md)、[MCP 工具手册](MCP_TOOLS.md)、[Control API v0（兼容基准）](CONTROL_API_V0.md)、[Scene Nodes API v1](SCENE_NODES_API_V1.md) |
| 为 VMD 源曲线提供面部拟合 | [VMD 源通道服务](VMD_SOURCE_MORPH.md) |
| 读写动作与镜头文件 | [动作文件格式](formats/ACTION_FORMATS.md) |
| 开发宿主插件 | [GakuLoader 插件指南](https://github.com/Gaku-Mod-Tools/GakuLoader/blob/main/docs/PLUGIN_DEVELOPMENT.md) |
| 读取场景角色名单 | [角色名单 API](ACTOR_ROSTER_API_V1.md) |
| 使用实验性多人舞台 | [摄影多人舞台](ENSEMBLE_STAGE_V1.md) |
| 配置实验性布光与视频 | [Stage Studio](STAGE_STUDIO.md) |
| 查看组件许可 | [第三方通知](../THIRD_PARTY_NOTICES.md) |

## 源码维护

发布线的源码范围与逐文件身份随该仓库的审核与清单文件维护；开发线的协作和历史记录保留在对应仓库。Agent 工作规则从 [AGENTS.md](../AGENTS.md) 开始。
