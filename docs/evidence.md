# 最新验证摘要

**双人联机**　Linux Debug 86/86 和独立公共头通过。[双客户端测试](../tests/lan/CoopTest.cpp)走实际 TCP 回环和界面命中，使用短战斗参数验证四层登顶、双方同时提交、撤销、协议拒绝。两份 Axmol 客户端在同一台 Linux 虚拟显示器上完成自动发现、准备、回潮与重击、确认及敌方行动。未以此替代 Android 与 Windows 实机互联。

**战斗动画**　Linux Debug、Release 及 AddressSanitizer 与 UndefinedBehaviorSanitizer 各 72/72 通过，公开头单独编译通过，内存检查关闭泄漏检测。[新增用例](../tests/viewmodel/GameTest.cpp)覆盖战位、播放快照、多段与同批命中、护盾、死亡、复活、敌方行动和功能牌。Linux 虚拟显示器上运行 Axmol Release 客户端，奶蛙先承受蘑菇和蝙蝠攻击，再用连刺、星陨、重击进入奖励页。另一次连续两回合分别点跳过和按 Esc，生命值依次为 40、33、26，未重复扣血。

**战场纵深与手牌转盘**　Linux 本地 Debug 和 Release 各 67/67 通过，公开头单独编译通过。[转盘测试](../tests/viewmodel/GameTest.cpp)覆盖旋转边界、重叠命中、六张同名牌的实例选择、弹窗与回合切换。Axmol Release 客户端在 Linux 虚拟显示器上进入[露台战斗](screenshots/Battle.png)。鼠标左右拖动能往返，方向键和滚轮各将第 3 张转到第 4 张再转回。打开牌组时输入不会转动下方手牌。

**单机选角与实战**　Linux 本地 Debug 和 Release 各 64/64 通过，公开头单独编译通过。[界面测试](../tests/viewmodel/GameTest.cpp)核对五角色同种子开局、弹层阻断、首次选路后锁定、登顶与重开。复现见[构建与测试](development/build.md)，用例对应关系见[规则样例](gameplay/README.md)。

本地运行 Axmol Release 客户端，在虚拟显示器上逐一点击[五个选角按钮](screenshots/Map.png)，再点苔石小径进入[首场战斗](screenshots/Battle.png)。五局均完成选牌和指定目标。奶蛙、奶鸡的击掌造成 3 点伤害，奶鼠、奶狗的重击造成 10 点伤害，奶蛋的飞针造成 10 点伤害并抽一张。每次启动会重新洗牌，复测时按实际手牌操作。

下表中远端构建和运行时检查记录对应[首版客户端](https://github.com/nilesthump/MilkTower/commit/a2b3d505b83841381139cf9e1cae61bd60bb0328)。

| 范围 | 结果 | 覆盖边界 |
| --- | --- | --- |
| Debug 与 Release | [四组均 62/62](https://github.com/nilesthump/MilkTower/actions/runs/52144032057) | Windows 与 Linux 分别执行 Debug 和 Release。原 41 项加 5 项牌组、7 项爬塔和 9 项界面测试。公开头单独编译通过 |
| Windows x64 | [构建通过](https://github.com/nilesthump/MilkTower/actions/runs/52144032015) | Release GUI 可执行文件、运行时 DLL、着色器与资源。核对下载 ZIP 校验值、可执行格式和打包资源 |
| Android arm64 | [构建通过](https://github.com/nilesthump/MilkTower/actions/runs/52144032054) | 调试 APK 的 v2 签名、JNI 入口、arm64 库、16 KiB 对齐、54 个着色器、中文字体、两张像素素材与四份 JSON |
| 牌组与地图 | 通过 | 起手、换回合弃牌、重洗、消耗、退款、跨战斗生命与选牌。测试使用真实 JSON，在两条路径覆盖全部七个节点 |
| 控件交互 | 通过 | 通过界面按钮坐标选路、翻页、指定目标、结束与撤销、奖励、首领胜利、战败重开。翻页会清除上一页的选中状态 |
| 仅用 JSON 加牌 | 通过 | 编译后从 3 张增加到 6 张，逐张检查[即时与延迟结果](gameplay/README.md)。另加临时牌并将伤害 4 改为 7，剩余生命 6 变为 3。可执行文件前后 SHA-256 相同 |
| 目录与操作 | 通过 | 重复定义、错误类型、错误引用、重复键、超预算文档均拒绝。新旧快照分别结算 7 和 2 点伤害。文字试玩包含三张混合牌连用、撤销、胜负两种终局 |
| 单角色与双角色 | 均打到胜利 | 单角色经历敌方行动后补牌，第二回合取胜。双角色后手先登记，第一轮后敌人剩 13 血，角色费用为 3 和 1，同回合继续操作 |
| 伤害与死亡 | 通过 | 两张牌对防御和护盾的总伤害依次为 5、9、8、0。另核对群攻反击时点、复活、双灭先后与命中归属 |
| 提交与恢复 | 通过 | 非法出牌和溢出无副作用，超出预算保留已提交抽牌并丢弃延迟段。重新执行后与一次成功的完整状态和事件一致。只用内存副本 |
| 运行时检查 | 首版图形逻辑 62/62 通过 | GCC AddressSanitizer 与 UndefinedBehaviorSanitizer，关闭了泄漏检测 |
| 依赖、格式 | 通过 | 引擎与无头测试分开配置。MilkContent 解析卡牌，启动装配辅助库 MilkTowerSetup 解析分层地图，两者都不向逻辑或表现层暴露 JSON。自主维护的改动通过 clang-format 检查 |
| 架构与治理 | 已核对 | 85 条 ADR、16 对图源与 SVG、相对链接。GitHub 两套规则仅保护 main，PR 规则仅对 Owner 例外，历史保护无例外 |

本地无头验证环境为 Linux x86-64、GCC 14.2、CMake 3.31.6、GoogleTest 1.15.2。控件坐标测试不包含系统触摸事件或硬件渲染。Windows 与 Android 实机、网络同步、存档迁移和正式发布包尚未验收。
