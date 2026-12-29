# 文档导航

[项目首页](../README.md) · [协作规则](../AGENTS.md) · [图册](models/README.md) · [决策索引](adr/README.md) · [验证状态](evidence.md)

第一次阅读建议按[总体架构](architecture.md)、[模块边界](components.md)、[全局审查](review.md)的顺序。核对前 85 条决策可直接打开[玩法与会话覆盖表](adr/coverage-game.md)和[客户端与工程覆盖表](adr/coverage-engineering.md)。新规则见 [ADR-086](adr/campaign.md)。

| 想做的事 | 行为设计 | 需要同步检查 |
| --- | --- | --- |
| 增加一张卡牌 | [战斗与回合](architecture/battle.md) | [内容契约](contracts/content.md)、[规则案例](gameplay/README.md) |
| 查看三层远征 | [地图、天气与怪物](campaign.md) | [装备、宝物与金币](economy.md)、[开局流程](architecture/lan.md) |
| 增加地图与事件 | [章节、随机数与节点](architecture/adventure.md) | [运行时声明](contracts/content.md)、[状态恢复](architecture/recovery.md) |
| 修改联机或接管 | [控制权、组房与重连](architecture/lan.md) | [消息契约](contracts/protocol.md)、[会话接口](contracts/session.md) |
| 改存档或版本 | [检查点、分叉与迁移](architecture/recovery.md) | [消息与持久化结果](contracts/protocol.md)、[发布规范](releases/README.md) |
| 改 UI 与动画 | [表现层](architecture/client.md) | [投影和线程交接](contracts/session.md)、[规则案例](gameplay/README.md) |
| 新增依赖与目标 | [构建及目录](development/build.md) | [模块清单](contracts/modules.json)、[编码规范](development/cpp.md) |
| 规划验证与发布 | [测试设计](development/testing.md) | [GitHub 治理](github.md)、[版本规范](releases/README.md) |

## 文档的职责

- ADR 记录为什么选定一种方案，设计专题和契约给出执行细节，模型图表达关系与顺序。未决定的事项集中在[审查页](review.md)。
- 有意修改既有决策时，保留原编号和取舍，新增条目标出替代关系，更新受影响专题、图源、用例和接口。
- 目标架构描述未来工程。是否有可运行构建、CI 或设备验证，查看[最新证据](evidence.md)。
