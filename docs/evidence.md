# 最新验证摘要

**首个无头战斗闭环**　Linux x86-64，GCC 14.2、CMake 3.31.6、GoogleTest 1.15.2。复现见[构建与测试](development/build.md)，用例对应关系见[规则样例](gameplay/README.md)。

| 范围 | 结果 | 覆盖边界 |
| --- | --- | --- |
| Debug 与 Release | 各 32/32 通过 | 31 个 GoogleTest 和 1 个无头冒烟测试。两种配置的示例输出逐字一致，公开头单独编译通过 |
| 单角色与双角色 | 均打到胜利 | 单角色经历敌方行动后补牌，第二回合取胜。双角色后手先登记，第一轮后敌人剩 13 血，角色费用为 3 和 1，同回合继续操作 |
| 伤害与死亡 | 通过 | 两张牌对防御和护盾的总伤害依次为 5、9、8、0。另核对群攻反击时点、复活、双灭先后与命中归属 |
| 提交与恢复 | 通过 | 非法出牌和溢出无副作用，超出预算保留已提交抽牌并丢弃延迟段。重新执行后与一次成功的完整状态和事件一致。只用内存副本 |
| 运行时检查 | 32/32 通过 | GCC AddressSanitizer 与 UndefinedBehaviorSanitizer，关闭了泄漏检测 |
| 依赖、格式 | 通过 | 关闭测试可离线构建。实际应用目标仅 MilkHeadless 依赖 MilkCore，核心无外部链接依赖。源码包含关系与[允许边](contracts/modules.json)一致。clang-format 19.1.7 和 clang-tidy 19.1.0 按仓库配置检查 |
| 架构与治理 | 已核对 | 85 条 ADR、16 对图源与 SVG、相对链接。GitHub 两套规则仅保护 main，PR 规则仅对 Owner 例外，历史保护无例外 |

本页记录本地执行结果。远端作业按[对应提交的运行记录](https://github.com/nilesthump/MilkTower/actions)核对。尚未验收 Axmol 客户端、Android 实机、网络同步、存档迁移、完整爬塔和发布包。
