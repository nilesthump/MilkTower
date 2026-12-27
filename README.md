# MilkTower

面向 **Windows 和 Android** 的像素风卡牌爬塔游戏。支持离线单机、本地一人控制多个角色，以及局域网合作。两端都可以担任房主。

**当前阶段为架构设计。** 仓库提供设计决策、模块契约、模型图和协作约定。尚无可运行客户端、安装包或实机测试结果。

[文档导航](docs/index.md) · [架构审查](docs/review.md) · [模型图册](docs/models/README.md) · [决策索引](docs/adr/README.md) · [参与开发](CONTRIBUTING.md)

## 一次出牌如何到达所有设备

以一张先抽牌、再攻击的卡为例。房主立即结算抽牌，等所有角色完成选择后再按规则执行攻击。如果目标在这期间死亡，抽牌仍然有效，卡牌和费用不退。单机也执行同一套规则，只有一个角色时无需等待网络或额外确认。

![本地操作和局域网命令共同进入权威会话，结算后分别驱动画面、同步和保存](docs/models/rendered/overview.svg)

[查看这张图的源文件](docs/models/overview.mmd) · [完整时序](docs/models/rendered/play.svg)

## 从哪个问题开始读

| 设计问题 | 对应文档 |
| --- | --- |
| 为什么规则可以脱离 Axmol 独立运行？ | [总体架构](docs/architecture.md) · [模块与接口](docs/components.md) |
| 五次两点和一次十点如何分别计算？ | [战斗结算](docs/architecture/battle.md) · [声明式内容](docs/contracts/content.md) |
| 选路、商店、剧情和随机数如何避免重抽？ | [爬塔流程](docs/architecture/adventure.md) |
| 两个人能否接管五个角色？房主掉线怎么办？ | [局域网会话](docs/architecture/lan.md) · [协议](docs/contracts/protocol.md) · [存档恢复](docs/architecture/recovery.md) |
| 动画播放到一半能否继续操作？ | [表现层](docs/architecture/client.md) |
| 如何治理主分支、编码、构建与测试？ | [仓库约定](AGENTS.md) · [开发与验证](docs/development/build.md) |

工程以 **Axmol + C++20** 为基础。战斗流程在编译期声明，卡牌效果、地图和剧情通过受约束的数据定义。联机采用 Asio、TCP 和 UDP，通信与存档分别使用独立的 Protobuf 定义，SQLite 管理各设备的存档副本。
