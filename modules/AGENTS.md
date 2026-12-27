# 业务模块与适配器

继承[仓库协作约定](../AGENTS.md)。修改前确认调用方、公开值和线程归属，按目录查对应契约。跨目录改动合并所需的验证范围。

| 目录 | 先读 | 复核入口 |
| --- | --- | --- |
| core、content | [战斗](../docs/architecture/battle.md)、[声明](../docs/contracts/content.md) | [能力](../tests/core/AbilityTest.cpp)、[规则目录](../tests/content/CatalogTest.cpp)、[可移植向量](../tests/portable/Vectors.cpp) |
| application、ports | [爬塔](../docs/architecture/adventure.md)、[会话](../docs/contracts/session.md) | [生成与投票](../tests/application/StageTest.cpp)、[恢复](../tests/application/ArchiveTest.cpp) |
| network、protocol、storage | [协议](../docs/contracts/protocol.md)、[恢复](../docs/architecture/recovery.md) | [互读](../tests/network/InteropTest.cpp)、[回环](../tests/network/LinkTest.cpp)、[存储](../tests/storage/StoreTest.cpp) |
| viewmodel、presentation | [客户端](../docs/architecture/client.md)、[会话](../docs/contracts/session.md) | [控件与投影](../tests/viewmodel/GameTest.cpp)、[表现配置](../tests/PresentationTests.cpp) |

公开契约修改后运行 `python tools/milk.py impact` 检查调用方。改协议、状态版本或分支来源时核对旧输入、拒绝路径和恢复后的下一步。同一机器的两份运行实例不能代替两台设备互联。生成代码从各自的 .proto 更新，见[构建说明](../docs/development/build.md)。
