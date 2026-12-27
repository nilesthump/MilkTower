# MilkTower 协作约定

## Owner 直接在 main 上改

**Owner（nilesthump）及受 Owner 委托、以 Owner 身份操作的 Agent，默认直接在 main 上修改、提交和普通推送。无需创建任务分支或 Pull Request。** Owner 明确指定其他流程时依照该任务。其他贡献者从最新 main 开分支，通过 PR 提交。

先核对仓库、身份、远端 main 和工作区已有改动。只提交当前任务涉及的文件。远端前进时先合入变化并重新验证。禁止强制推送、重写公开历史、删除 main 或覆盖他人尚未提交的改动。详见[协作与发布](docs/github.md)。

## 按任务阅读

先看[文档导航](docs/index.md)和目标目录下的 AGENTS.md，按本次影响查阅资料，不要求每次通读所有设计。

| 改动 | 先读 |
| --- | --- |
| 状态机、卡牌、效果 | [战斗](docs/architecture/battle.md)、[内容契约](docs/contracts/content.md)、[案例](docs/gameplay/README.md) |
| 探索、奖励、事件 | [爬塔](docs/architecture/adventure.md)、[内容契约](docs/contracts/content.md) |
| 联机、存档 | [房间](docs/architecture/lan.md)、[协议](docs/contracts/protocol.md)、[恢复](docs/architecture/recovery.md) |
| UI、动画、资源 | [客户端](docs/architecture/client.md)、[会话契约](docs/contracts/session.md) |
| 模块边界、工具链 | [目标清单](docs/contracts/modules.json)、[模块说明](docs/components.md)、[构建](docs/development/build.md) |

## 约束和验证

- 先确认任务范围。当前实现覆盖无头战斗、单机爬塔、局域网合作与 Axmol 图形客户端。未实现的构建和测试不能写成已通过。仅要求设计时，不添加游戏代码、空工程和安装包。
- 允许必要的跨模块变更。模块内部变更验证对应行为，公开契约变更再核对调用方，架构或兼容性变化同步更新[决策](docs/adr/README.md)、图源、渲染图和关联回归范围。改动涉及其他工作者时分配不重叠的文件范围。
- 领域层纯 C++20，禁止引擎、协议生成类、SQL、文件、系统时钟和全局可变状态。单机与房主共用规则路径。逻辑线程独占写入。跨模块仅用公开接口，遵守[编码规范](docs/development/cpp.md)。
- 发布前检查目标平台、旧档、规则内容及联机兼容性。任何资源入库前核对来源与可分发范围。不要提交密钥、私人存档和本机设置。
- 按[测试设计](docs/development/testing.md)选择验证，列出实际执行、人工检查和未验证项。中文提交摘要，使用 `type(scope): 中文说明`。不要自动发版。
