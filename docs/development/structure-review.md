# 结构审查记录

[审查阈值](cpp.md) · [工程检查](build.md) · [模块边界](../components.md) · [验证矩阵](testing.md)

这次复核以双端联机、存储和表现改动后的源码为范围。初次拆出战斗页、地图页和会话处理后，扫描提示 32 项。随后播放投影增加了逐波命中处理，`submitWithPlayback` 也进入强制审查范围。后续跨机恢复场景增加了分支校验，联机集成测试另有 1 项有效行数超过阈值。下表覆盖 33 个业务函数与 1 个测试场景。建议级别的文件和类指标仍在当次报告中保留。

先运行 `python tools/milk.py check`，查看 `build/review/report.txt` 中的强制审查项，或在 `report.json` 的 `metrics` 内筛选 `review` 含 `required` 的记录。按文件和函数名定位，格式化后行号可能移动。表中数字是本次扫描的圈复杂度，另注明嵌套超限。它们不是放宽后的阈值。改动同一函数时需要再次核查职责、分割成本和回归范围。

## 先复核哪些风险

1. **读档与联机拒绝路径**。先看错误输入会不会落入有效分支、失败是否泄漏半份状态、旧操作能否越过新控制窗口。任何一处改变都应复核后续第一次合法操作。
2. **结算和节点提交**。先确认同一批操作只提交一次，并在顺序、回滚和随机游标一致后再考虑拆分。
3. **界面投影与事件**。把按屏幕拼装坐标和按意图修改状态分开。抽取绘制助手时保持命中区、战位和动画时序对应。

下表给出保留成本和下次修改时优先拆出的职责。验证列列出必须关注的断言入口，具体执行结果以[最新验证摘要](../evidence.md)为准。表内没有自动豁免或替代代码评审的规则。

## 存档与规则输入，5 项

| 实现和指标 | 审查结论与拆分边界 | 回归重点 |
| --- | --- | --- |
| [Archive.cpp](../../modules/application/src/Archive.cpp) 的 `validPlayers` 35、`validMap` 34 | 分开检查人员身份与地图拓扑。保留同一集合内的交叉约束，逐个拆成布尔函数会重复传递身份集合。新增牌区或节点类型时先抽出对应集合校验，保留最终引用完整性检查。 | [损坏、遗漏与多余记录](../../tests/application/ArchiveTest.cpp)，复核失败时原局仍可操作 |
| [Archive.cpp](../../modules/application/src/Archive.cpp) 的 `RunArchive::restore` 30 | 解码、校验、候选重建需要单一发布点。分层修改当前局容易留下局部变更。优先将版本分派和字段读取移到纯解码函数，保留候选替换的唯一出口。 | [待执行操作和交易草稿](../../tests/application/ArchiveTest.cpp)、[副本校正](../../tests/lan/RecoveryTest.cpp) |
| [Restore.cpp](../../modules/core/src/battle/Restore.cpp) 的 `Battle::restore` 39、[Validation.cpp](../../modules/core/src/rules/Validation.cpp) 的 `validateSetup` 28 | 旧局可能保留已经消耗的限次、待结算动作和已抽的牌。直接合并两条校验路径会错误应用开局不变量。可共用身份唯一性、数值范围检查，继续单列恢复游标与阶段合法性。 | [反应次数与恢复位置](../../tests/core/AbilityTest.cpp)、[非法身份和预算](../../tests/core/TransactionTest.cpp)、[固定待结算向量](../../tests/portable/Vectors.cpp) |

## 节点、生成与投票，7 项

| 实现和指标 | 审查结论与拆分边界 | 回归重点 |
| --- | --- | --- |
| [Decision.cpp](../../modules/application/src/Decision.cpp) 的 `decision::prepare` 23、`Run::resolveOptions` 29、`Run::transfer` 21 | 三者分别拥有候选生成、统一结算和控制转移。保留团队资源的单次提交和控制变化后的重新投票。后续可将不同投票策略的计票移到只读函数，避免让策略同时改余额和控制表。 | [冲突购买、撤回、接管和一人一票](../../tests/application/StageTest.cpp)、[旧控制代次](../../tests/lan/RecoveryTest.cpp) |
| [NodeFlow.cpp](../../modules/application/src/NodeFlow.cpp) 的 `decision::validFlow` 26、[TowerFile.cpp](../../apps/game/TowerFile.cpp) 的 `readNode` 25 | 声明解析与局内状态校验分属装配和应用。让运行时读取 JSON 会把文件与解析库带入逻辑层。保留当前边界，新增节点时按类型抽离解码和校验，分别处理缺省值与陈旧状态。 | [声明模式与遭遇](../../tests/application/StageTest.cpp)、[恢复草稿](../../tests/application/ArchiveTest.cpp) |
| [Stage.cpp](../../modules/application/src/Stage.cpp) 的 `prepareNode` 28、`generate` 26 | 首次进入的实例化与开局拓扑生成分别耗用随机流。提前实例化会改变首次进入时的队伍条件。允许抽取只读候选过滤与可达性判定，先锁定随机消费顺序和重试边界。 | [固定种子、拒绝后游标、可达性和规模](../../tests/application/StageTest.cpp) |

## 会话、复制与存储，8 项

| 实现和指标 | 审查结论与拆分边界 | 回归重点 |
| --- | --- | --- |
| [Progress.cpp](../../modules/application/src/Progress.cpp) 的 `Progress::observe` 39 | 同一稳定状态同时决定内存副本、轮次写入和节点屏障。把条件分散到各页面会造成漏存或多次确认。优先提取纯边界分类函数，统一分配版本、更新游标和排队写入。 | [双方事务确认和重试](../../tests/lan/CoopTest.cpp)、[迟到轮次及独立节点备份](../../tests/storage/StoreTest.cpp) |
| [Replica.cpp](../../modules/application/src/Replica.cpp) 的 `Room::replicate` 37 | 快照、增量和校正请求依赖相同会话基线。保留版本检查与替换的原子边界，先抽出纯粹的字段校验和候选副本生成，不能在验证完成前播放事件。 | [基线丢失、损坏增量和重复回执](../../tests/lan/RecoveryTest.cpp) |
| [Room.cpp](../../modules/application/src/Room.cpp) 的 `allowed` 36、`Room::authorize` 36 | 阶段权限与请求身份、序号、控制代次分开。授权只在房主路径执行。后续按阶段提取权限表，保留幂等检查与实际提交相邻，避免同一请求被消费两次。 | [双方输入与接管](../../tests/lan/CoopTest.cpp)、[过期指令和重复请求](../../tests/lan/RecoveryTest.cpp) |
| [Room.cpp](../../modules/application/src/Room.cpp) 的 `Room::handshake` 35、`Room::receive` 31、`Room::poll` 29 | 建连协商、单帧分发与网络推进分别维护一条入口。网络线程直接调领域会破坏单写者。优先将兼容判定提为值结果，保留连接切换、超时和重新握手的顺序。 | [关闭后重开和线程唤醒](../../tests/network/LinkTest.cpp)、[错误票据、重连和核心版本](../../tests/lan/RecoveryTest.cpp) |
| [Frame.cpp](../../modules/protocol/src/Frame.cpp) 的 `decode` 27 | 封闭协议要求检查重复字段、宽度、长度和截断。改用默认宽松解析会改变拒绝语义。拆解变长整数读取时保留报文大小与字段集合的统一判定。 | [生成代码双向互读与非法帧](../../tests/network/InteropTest.cpp) |

## 战斗状态和结算，2 项

| 实现和指标 | 审查结论与拆分边界 | 回归重点 |
| --- | --- | --- |
| [Battle.cpp](../../modules/core/src/battle/Battle.cpp) 的 `transition` 嵌套 6 层 | 最深处是进入敌方阶段时按角色清理手牌。保留状态表与窗口递增相邻，优先将每个角色的普通卡牌弃置提取为单一操作。不能在可撤销的缓冲阶段提前执行。 | [回合截止和撤销](../../tests/core/TurnTest.cpp)、[牌区和重洗](../../tests/core/DeckTest.cpp) |
| [Resolution.cpp](../../modules/core/src/battle/Resolution.cpp) 的 `resolveAttack` 21 | 攻击批次内写入、死亡和反应时点彼此相关，任意拆出逐目标回调可能切开群攻。先抽取目标排序和批次构造，再检查触发顺序与反击。 | [分批和来源策略](../../tests/core/AbilityTest.cpp)、[结算顺序](../../tests/core/ResolutionTest.cpp)、[伤害属性](../../tests/portable/Vectors.cpp) |

## 界面与播放，11 项

| 实现和指标 | 审查结论与拆分边界 | 回归重点 |
| --- | --- | --- |
| [CombatMotion.cpp](../../modules/presentation/src/CombatMotion.cpp) 的 `CombatMotion::sample` 27、[Puppet.cpp](../../modules/presentation/src/Puppet.cpp) 的 `Puppet::pose` 22 | 时间采样与局部姿态职责不同。拆到角色各自的时间轴会重复维护命中时点。允许抽取独立姿态曲线，共用每批次的起止时间。 | [时间线](../../tests/PresentationTests.cpp)、[画面回归](../../.github/workflows/client.yml)，五角色与怪物的关节、遮挡仍需逐帧目检 |
| [BattleScreen.cpp](../../modules/viewmodel/src/BattleScreen.cpp) 的 `drawPartner` 24、`Game::drawBattle` 25 | 组队战位和单人战斗共用坐标系。保留卡牌、人物与目标的同一帧投影。增加召唤物等新战位前先抽取纯坐标推导，避免显示位置与命中区分别计算。 | [转盘与重叠命中](../../tests/viewmodel/GameTest.cpp)、[世界缩放](../../tests/PresentationTests.cpp) |
| [Game.cpp](../../modules/viewmodel/src/Game.cpp) 的 `Game::navigate` 24、[Session.cpp](../../modules/viewmodel/src/Session.cpp) 的 `Game::apply` 24 | 本地页面导航与提交应用命令已经分开。后续按页面拆导航，保留统一的意图提交入口，避免离线和联机各写一份规则。 | [非法操作与弹层](../../tests/viewmodel/GameTest.cpp)、[排队触摸](../../tests/lan/RecoveryTest.cpp) |
| [Lobby.cpp](../../modules/viewmodel/src/Lobby.cpp) 的 `Game::drawLan` 37、`Game::lobbyButton` 38 | 搜索、直连、准备及断线状态共享房间数据，绘制与输入分开。优先按房间阶段拆直连编辑和控制分配，保持同一按钮只生成一次意图。 | [双人开局](../../tests/lan/CoopTest.cpp)、[重连和超时](../../tests/lan/RecoveryTest.cpp) |
| [Screen.cpp](../../modules/viewmodel/src/Screen.cpp) 的 `Game::drawSeats` 23、`Game::buildScreen` 30 | 画面总入口已分离地图、战斗与会话。座位列表需统一使用控制表。若增加新页面，提取只读列表投影，避免界面保留过期控制权。 | [五人控制和队伍投影](../../tests/viewmodel/GameTest.cpp)、[席位转移](../../tests/lan/CoopTest.cpp) |
| [Playback.cpp](../../modules/viewmodel/src/Playback.cpp) 的 `submitWithPlayback` 22 | 追加复核项。提交可能直接离开战场，因此必须在提交前保留旧战位，按事件顺序生成播放批次。下一步可以分离事件到节拍的纯转换，不能重新推导命中或修改伤害。 | [多段、群攻和死亡演出](../../tests/viewmodel/GameTest.cpp)、[重复回复只播放一次](../../tests/lan/RecoveryTest.cpp) |

## 联机集成场景，1 项

[CoopTest.cpp](../../tests/lan/CoopTest.cpp) 的 `Coop.HostTransfersMissingRulesAndBothMachinesResumePendingPlayOffline` 有 125 个有效行。该场景通过两份独立会话，在未完成结算时保留原手牌、抽牌结果及副本来源，断开后分别恢复并比较后续动作。若拆成互不相干的测试，就要人为构造中间档案，无法发现补传与真实恢复之间的状态丢失。保留整条操作链。需要扩充流程时优先抽出固定开局、选牌和副本对照助手，关键状态断言仍放在各提交边界。对局部读档错误，另用[恢复测试](../../tests/application/ArchiveTest.cpp)和[联机故障测试](../../tests/lan/RecoveryTest.cpp)缩小定位范围。

## 其他审查点

- 两个统计口径要分开。多项短路判断也会提高圈复杂度，不能按行数较短就免除规则校验和权限判断的复核。模板、条件编译和默认大括号参数可能触发语法树提示，需结合实际编译判断。
- 类指标用于寻找多项变化原因。优先检查 `Game`、房间服务和根场景的输入、播放、会话和生命周期耦合。状态容器和数据消息按字段完整性、取值范围和所有权复核。
- 当前记录没有授权无条件保留超限代码。若复跑出现新函数、指标明显上升或验证入口变化，应按新结果补充记录。自动测试不能证明所有拒绝路径、并发交错和平台显示都已覆盖。
