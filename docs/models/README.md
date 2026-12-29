# 模型图册

[总体架构](../architecture.md) · [模块边界](../components.md) · [架构审查](../review.md)

每行对应一份源图与一份 SVG。点击图名查看大图。本页依赖图属于目标设计。源码与构建信息提取出的依赖图由[工程审查入口](../development/build.md)单独输出。

| 图与预览 | 类型 | 源图 | 说明 |
| --- | --- | --- | --- |
| [01　单机与联机共用规则](rendered/overview.svg) | 数据流 | [MMD](overview.mmd) | [主路径](../architecture.md) |
| [02　跨设备部署](rendered/deployment.svg) | UML 部署图 | [PlantUML](deployment.puml) | [局域网](../architecture/lan.md) |
| [03　模块依赖](rendered/components.svg) | UML 组件图 | [PlantUML](components.puml) | [编译边界](../components.md) |
| [04　内核子系统](rendered/core.svg) | 依赖图 | [MMD](core.mmd) | [内部依赖](../components.md) |
| [05　领域状态和卡牌](rendered/domain.svg) | UML 类图 | [PlantUML](domain.puml) | [身份与生命周期](../architecture.md) |
| [06　本局状态](rendered/run.svg) | 状态图 | [MMD](run.mmd) | [状态机](../architecture.md) |
| [07　地图和节点](rendered/adventure.svg) | 活动流程 | [MMD](adventure.mmd) | [章节与节点](../architecture/adventure.md) |
| [08　玩家回合](rendered/battle-turn.svg) | 活动流程 | [MMD](battle-turn.mmd) | [时序与结束](../architecture/battle.md) |
| [09　从抽牌到伤害](rendered/play.svg) | 时序图 | [MMD](play.mmd) | [混合牌路径](../architecture.md) |
| [10　反应与结算](rendered/resolution.svg) | UML 时序图 | [PlantUML](resolution.puml) | [深度优先](../architecture/battle.md) |
| [11　角色与控制权](rendered/control.svg) | UML 类图 | [PlantUML](control.puml) | [接管](../architecture/lan.md) |
| [12　参与者断线](rendered/room.svg) | 状态图 | [MMD](room.mmd) | [重连](../architecture/lan.md) |
| [13　并发与补发](rendered/lan-sync.svg) | 时序图 | [MMD](lan-sync.mmd) | [幂等语义](../contracts/protocol.md) |
| [14　存档数据](rendered/storage.svg) | ER 图 | [MMD](storage.mmd) | [独立副本](../architecture/recovery.md) |
| [15　界面分工](rendered/client.svg) | UML 类图 | [PlantUML](client.puml) | [输入与投影](../architecture/client.md) |
| [16　逐击显示与跳过](rendered/playback.svg) | 时序图 | [MMD](playback.mmd) | [双时间线](../architecture/client.md) |
| [17　选角与恢复](rendered/preparation.svg) | 流程图 | [MMD](preparation.mmd) | [房间准备](../architecture/lan.md) |

## 维护与复核

1. 只编辑源图，正文使用同一份 SVG。Mermaid 使用 [mermaid.json](mermaid.json)，PlantUML 的显示设置放在源图内。中文标签需要 CJK 字体。
2. 在本目录使用 Mermaid CLI 11.17.1 或 PlantUML 渲染。模板命令分别为 `mmdc -i overview.mmd -o rendered/overview.svg -c mermaid.json -b white -w 1500` 和 `java -jar plantuml.jar -charset UTF-8 -tsvg -o rendered components.puml`。渲染工具由本机提供，不随仓库分发。
3. 基线生成时将自适应 SVG 的宽高设置为 viewBox 尺寸，移除 PlantUML 自动附带的注释。重新生成后核对箭头、文字、图例与缩放，确保没有脚本或外部资源。引擎版本和字体可能影响布局。
4. 在同一提交更新源图、预览、索引和依赖它的设计。错误图、空文件、断链和旧预览均视为未完成。自动生成和持续校验计划见[构建与验证](../development/testing.md)。
