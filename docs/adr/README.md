# 架构决策索引

[文档导航](../index.md) · [结论与待定项](../review.md) · [图册](../models/README.md)

从分组选择具体编号可跳转到对应依据和影响。逐条查看实现位置、验证入口与边界，请读 [001–046 玩法与会话](coverage-game.md) 和 [047–085 客户端与工程](coverage-engineering.md)。当前版本的执行结果见[验证摘要](../evidence.md)。

| 范围 | 内容 |
| --- | --- |
| [086](campaign.md) | 三层远征、房间准备、玩家钱包与存档兼容 |
| [001 至 027](gameplay.md) | 领域、声明、地图与战斗 |
| [028 至 046](session.md) | 会话、联机、存档与兼容性 |
| [047 至 078](engineering.md) | 表现、工程、规范与模块治理 |
| [079 至 085](governance.md) | 文档、协作、验证与发布 |

## 新版远征

- [ADR-086 新规则包的远征、开局和资源归属](campaign.md)

## ADR-001 至 ADR-027　游戏内核与玩法

- [ADR-001 独立的 C++20 内核](gameplay.md#adr-001-独立的-c20-内核)
- [ADR-002 用组合表达能力](gameplay.md#adr-002-用组合表达能力)
- [ADR-003 集中的 RunState 与分层状态机](gameplay.md#adr-003-集中的-runstate-与分层状态机)
- [ADR-004 区分编译期流程与运行时流程](gameplay.md#adr-004-区分编译期流程与运行时流程)
- [ADR-005 受约束的声明式内容](gameplay.md#adr-005-受约束的声明式内容)
- [ADR-006 批次结算与深度优先反应](gameplay.md#adr-006-批次结算与深度优先反应)
- [ADR-007 依冲突类型选择策略](gameplay.md#adr-007-依冲突类型选择策略)
- [ADR-008 用声明决定批次粒度](gameplay.md#adr-008-用声明决定批次粒度)
- [ADR-009 来源存活和死亡队列](gameplay.md#adr-009-来源存活和死亡队列)
- [ADR-010 触发排序与次数占用](gameplay.md#adr-010-触发排序与次数占用)
- [ADR-011 目标顺序](gameplay.md#adr-011-目标顺序)
- [ADR-012 上下文子种子与独立随机流](gameplay.md#adr-012-上下文子种子与独立随机流)
- [ADR-013 探索结果与战斗随机的区别](gameplay.md#adr-013-探索结果与战斗随机的区别)
- [ADR-014 受约束的有向无环地图](gameplay.md#adr-014-受约束的有向无环地图)
- [ADR-015 分层生成与首次进入](gameplay.md#adr-015-分层生成与首次进入)
- [ADR-016 共享路线、独立操作、统一提交](gameplay.md#adr-016-共享路线独立操作统一提交)
- [ADR-017 声明式决策策略](gameplay.md#adr-017-声明式决策策略)
- [ADR-018 明确资源所有者](gameplay.md#adr-018-明确资源所有者)
- [ADR-019 离线单机](gameplay.md#adr-019-离线单机)
- [ADR-020 即时功能与延迟伤害](gameplay.md#adr-020-即时功能与延迟伤害)
- [ADR-021 混合动作的执行进度](gameplay.md#adr-021-混合动作的执行进度)
- [ADR-022 攻击排序](gameplay.md#adr-022-攻击排序)
- [ADR-023 失效目标与资源返还](gameplay.md#adr-023-失效目标与资源返还)
- [ADR-024 等待结算稳定再判定回合结束](gameplay.md#adr-024-等待结算稳定再判定回合结束)
- [ADR-025 检查所有合法主动操作](gameplay.md#adr-025-检查所有合法主动操作)
- [ADR-026 可撤销的结束缓冲](gameplay.md#adr-026-可撤销的结束缓冲)
- [ADR-027 按效果依赖决定后续步骤](gameplay.md#adr-027-按效果依赖决定后续步骤)

## ADR-028 至 ADR-046　会话、联机与存档

- [ADR-028 房主权威混合同步](session.md#adr-028-房主权威混合同步)
- [ADR-029 UDP 发现与 TCP 通信](session.md#adr-029-udp-发现与-tcp-通信)
- [ADR-030 房主身份与存档所有权分离](session.md#adr-030-房主身份与存档所有权分离)
- [ADR-031 三级检查点](session.md#adr-031-三级检查点)
- [ADR-032 断线暂停与接管](session.md#adr-032-断线暂停与接管)
- [ADR-033 自由分配角色控制权](session.md#adr-033-自由分配角色控制权)
- [ADR-034 独立存档分叉](session.md#adr-034-独立存档分叉)
- [ADR-035 角色独立行动](session.md#adr-035-角色独立行动)
- [ADR-036 投票主体可声明](session.md#adr-036-投票主体可声明)
- [ADR-037 规模计算可声明](session.md#adr-037-规模计算可声明)
- [ADR-038 游戏模式独立声明](session.md#adr-038-游戏模式独立声明)
- [ADR-039 分级并发校验](session.md#adr-039-分级并发校验)
- [ADR-040 独立 Protobuf 网络协议](session.md#adr-040-独立-protobuf-网络协议)
- [ADR-041 领域对象增量与表现事件分离](session.md#adr-041-领域对象增量与表现事件分离)
- [ADR-042 单写者与分工线程](session.md#adr-042-单写者与分工线程)
- [ADR-043 SQLite 与存档 Protobuf](session.md#adr-043-sqlite-与存档-protobuf)
- [ADR-044 分级持久化确认](session.md#adr-044-分级持久化确认)
- [ADR-045 结构迁移与版本化规则包](session.md#adr-045-结构迁移与版本化规则包)
- [ADR-046 联机兼容与缺失内容同步](session.md#adr-046-联机兼容与缺失内容同步)

## ADR-047 至 078 · 客户端与工程

- [ADR-047 单向数据流与 MVVM](engineering.md#adr-047-单向数据流与-mvvm)
- [ADR-048 编译期界面骨架与运行时参数](engineering.md#adr-048-编译期界面骨架与运行时参数)
- [ADR-049 声明式动画图和时间线](engineering.md#adr-049-声明式动画图和时间线)
- [ADR-050 世界缩放与平台布局](engineering.md#adr-050-世界缩放与平台布局)
- [ADR-051 长生命周期根场景](engineering.md#adr-051-长生命周期根场景)
- [ADR-052 分组资源与内存预算](engineering.md#adr-052-分组资源与内存预算)
- [ADR-053 规则包与外观包独立](engineering.md#adr-053-规则包与外观包独立)
- [ADR-054 细粒度输入控制](engineering.md#adr-054-细粒度输入控制)
- [ADR-055 按依赖边界划分构建目标](engineering.md#adr-055-按依赖边界划分构建目标)
- [ADR-056 独立锁定引擎与统一依赖管理](engineering.md#adr-056-独立锁定引擎与统一依赖管理)
- [ADR-057 统一双端构建入口](engineering.md#adr-057-统一双端构建入口)
- [ADR-058 分阶段建设无头及跨平台测试](engineering.md#adr-058-分阶段建设无头及跨平台测试)
- [ADR-059 统一排版、命名和语言](engineering.md#adr-059-统一排版命名和语言)
- [ADR-060 以值语义与明确所有者管理资源](engineering.md#adr-060-以值语义与明确所有者管理资源)
- [ADR-061 长期引用使用强类型 ID](engineering.md#adr-061-长期引用使用强类型-id)
- [ADR-062 按错误性质分类处理](engineering.md#adr-062-按错误性质分类处理)
- [ADR-063 默认只读与不可变发布](engineering.md#adr-063-默认只读与不可变发布)
- [ADR-064 局部推导，公开接口显式标型](engineering.md#adr-064-局部推导公开接口显式标型)
- [ADR-065 组合优先与受限多态](engineering.md#adr-065-组合优先与受限多态)
- [ADR-066 分级引入 C++20 特性](engineering.md#adr-066-分级引入-c20-特性)
- [ADR-067 约束模板与实例化范围](engineering.md#adr-067-约束模板与实例化范围)
- [ADR-068 限制自主宏](engineering.md#adr-068-限制自主宏)
- [ADR-069 禁止全局可变业务状态](engineering.md#adr-069-禁止全局可变业务状态)
- [ADR-070 由 Bootstrap 显式装配](engineering.md#adr-070-由-bootstrap-显式装配)
- [ADR-071 函数复杂度两级审查](engineering.md#adr-071-函数复杂度两级审查)
- [ADR-072 文件规模两级审查](engineering.md#adr-072-文件规模两级审查)
- [ADR-073 类的职责优先](engineering.md#adr-073-类的职责优先)
- [ADR-074 物理隔离公共接口](engineering.md#adr-074-物理隔离公共接口)
- [ADR-075 按语义选择通信方式](engineering.md#adr-075-按语义选择通信方式)
- [ADR-076 通过下沉契约消除循环依赖](engineering.md#adr-076-通过下沉契约消除循环依赖)
- [ADR-077 对照目标与实际依赖](engineering.md#adr-077-对照目标与实际依赖)
- [ADR-078 按变更影响管理 Agent 工作](engineering.md#adr-078-按变更影响管理-agent-工作)

## ADR-079 至 ADR-085　仓库治理

- [ADR-079 分组记录决策](governance.md#adr-079-分组记录决策)
- [ADR-080 单份模型源与可读预览](governance.md#adr-080-单份模型源与可读预览)
- [ADR-081 结构化提交与中文说明](governance.md#adr-081-结构化提交与中文说明)
- [ADR-082 分级验证](governance.md#adr-082-分级验证)
- [ADR-083 最新摘要和独立归档](governance.md#adr-083-最新摘要和独立归档)
- [ADR-084 日历版本与构建号](governance.md#adr-084-日历版本与构建号)
- [ADR-085 按影响范围读取文档](governance.md#adr-085-按影响范围读取文档)
