# 客户端、工程和治理决策的实现与验证

[决策索引](README.md) · [工程决策](engineering.md) · [治理决策](governance.md) · [构建与审查](../development/build.md) · [最新验证摘要](../evidence.md)

本表把源码、可执行检查和验收缺口逐项关联。**有回归**表示存在直接断言，**已配置**表示可执行流程已接入仓库，**人工核查**表示主要依据是配置、约定和代码审查。具体提交的执行结果以验证摘要与对应作业日志为准。测试文件和工作流存在不能证明本次已运行。

在仓库根目录运行 `python tools/milk.py build headless` 可执行宿主测试。安装[审查工具依赖](../../tools/requirements.txt)后，可运行 `python -B -m unittest discover -s tests/tools` 和 `python tools/milk.py check --build-dir build/debug`。Windows 与 Android 设备上的输入、性能、生命周期和互联需另行验收。

## 画面、资源与输入

| 决策 | 实现或约定 | 验证入口 | 覆盖与缺口 |
| --- | --- | --- | --- |
| [ADR-047 单向数据流与 MVVM](engineering.md#adr-047-单向数据流与-mvvm) | [界面模型](../../modules/viewmodel/src/Game.cpp)、[逻辑线程](../../modules/viewmodel/src/Client.cpp)、[场景](../../modules/presentation/src/Scene.cpp) | [界面测试](../../tests/viewmodel/GameTest.cpp)、[双人测试](../../tests/lan/CoopTest.cpp) | **有回归**。逻辑线程接收带画面版本的输入，发布显示帧和表现事件。控件坐标测试不覆盖系统触摸分发。 |
| [ADR-048 编译期界面骨架与运行时参数](engineering.md#adr-048-编译期界面骨架与运行时参数) | [表现计划](../../modules/presentation/src/ClientPlan.cpp)、[外观参数](../../assets/ui/client.json)、[场景](../../modules/presentation/src/Scene.cpp) | [表现测试](../../tests/PresentationTests.cpp) | **有回归**。工具栏只接受已登记交互，按平台读取布局与资源。未知绑定和不合规资源会被拒绝。未验证所有设备上的字体和动态列表边界。 |
| [ADR-049 声明式动画图和时间线](engineering.md#adr-049-声明式动画图和时间线) | [表现计划](../../modules/presentation/src/ClientPlan.cpp)、[演出](../../modules/presentation/src/CombatMotion.cpp)、[场景](../../modules/presentation/src/Scene.cpp) | [表现测试](../../tests/PresentationTests.cpp)、[界面测试](../../tests/viewmodel/GameTest.cpp) | **有回归**。由命中批次和时间参数生成前后依赖，批内同时播放，积压时追赶或对齐最新投影。[多席结束和计时器](../../tests/viewmodel/NavigationTest.cpp)分别检查已生成的连击和下一批敌人行动。未验证所有中断点下的实际帧序。 |
| [ADR-050 世界缩放与平台布局](engineering.md#adr-050-世界缩放与平台布局) | [表现计划](../../modules/presentation/src/ClientPlan.cpp)、[场景](../../modules/presentation/src/Scene.cpp)、[外观参数](../../assets/ui/client.json) | [表现测试](../../tests/PresentationTests.cpp) | **有回归**。世界、页面和弹层分别缩放。测试检查正逆变换、留白和目标命中。仍需在高 DPI、异形屏和不同触控采样率下复核。 |
| [ADR-051 长生命周期根场景](engineering.md#adr-051-长生命周期根场景) | [装配](../../apps/game/Main.cpp)、[场景](../../modules/presentation/src/Scene.cpp)、[弹层栈](../../modules/viewmodel/include/milk/viewmodel/Game.hpp) | [页面切换与回退](../../tests/viewmodel/NavigationTest.cpp)、[压力投递](../../tests/lan/RecoveryTest.cpp) | **有回归**。根场景持有四个图层，页面以值保存焦点和回退状态，不持有输入订阅。覆盖嵌套返回、切席、跨回合清理焦点和旧触摸丢弃，设备上的长时间内存占用另测。 |
| [ADR-052 分组资源与内存预算](engineering.md#adr-052-分组资源与内存预算) | [表现计划](../../modules/presentation/src/ClientPlan.cpp)、[资源](../../modules/presentation/src/Visuals.cpp) | [表现测试](../../tests/PresentationTests.cpp) | **有回归**。按作用域合并加载，记录迟到完成、使用顺序和受保护纹理，回收无引用项。实际显存、解码峰值及驱动释放时机未测。 |
| [ADR-053 规则包与外观包独立](engineering.md#adr-053-规则包与外观包独立) | [规则装配](../../apps/game/Package.cpp)、[兼容图](../../apps/game/CompatibilityArt.cpp)、[补传协议](../../modules/application/src/Portraits.cpp) | [缺图重组与本机皮肤](../../tests/lan/RecoveryTest.cpp)、[外观配置](../../tests/PresentationTests.cpp) | **有回归**。规则和本地外观分开解析。按缺失位补齐限长像素数据，检查摘要和尺寸后只填空位。覆盖补传与保留本机外观，Linux 图形客户端已回采音乐、战斗音效与静音切换，Windows 和 Android 设备表现仍需复核。 |
| [ADR-054 细粒度输入控制](engineering.md#adr-054-细粒度输入控制) | [场景](../../modules/presentation/src/Scene.cpp)、[逻辑线程](../../modules/viewmodel/src/Client.cpp)、[界面模型](../../modules/viewmodel/src/Game.cpp) | [表现测试](../../tests/PresentationTests.cpp)、[界面测试](../../tests/viewmodel/GameTest.cpp) | **有回归**。播放期间保留查看、加速和跳过，限制战斗操作，按投影版本过滤旧输入。检查牌堆详情时优先按当前弹窗命中。双端快速切换和连续多指输入仍需实机验收。 |

## 构建和测试

| 决策 | 实现或约定 | 验证入口 | 覆盖与缺口 |
| --- | --- | --- | --- |
| [ADR-055 按依赖边界划分构建目标](engineering.md#adr-055-按依赖边界划分构建目标) | [构建目标](../../CMakeLists.txt)、[客户端构建](../../apps/game/CMakeLists.txt)、[依赖清单](../../docs/contracts/modules.json) | [依赖分析](../../tools/dependencies.py)、[工具测试](../../tests/tools/test_milk.py) | **有回归**。CMake 区分业务库、端口、生成物和启动装配。检查源码引用、核心内部边界和 File API 配置依赖。动态生成器表达式另需复核。 |
| [ADR-056 独立锁定引擎与统一依赖管理](engineering.md#adr-056-独立锁定引擎与统一依赖管理) | [打包](../../tools/build.py)、[网络构建](../../modules/network/CMakeLists.txt)、[存储构建](../../modules/storage/CMakeLists.txt) | [工具测试](../../tests/tools/test_milk.py)、[Windows作业](../../.github/workflows/client.yml)、[Android作业](../../.github/workflows/android.yml) | **有回归**。入口核对独立的引擎提交，其余依赖按固定版本或源码摘要获取。宿主维护生成文件，目标编译 C 运行库。离线覆盖第三方源码目录时仍须核对来源。 |
| [ADR-057 统一双端构建入口](engineering.md#adr-057-统一双端构建入口) | [统一入口](../../tools/milk.py)、[打包](../../tools/build.py)、[桌面预设](../../apps/game/CMakePresets.json)、[Gradle](../../platform/android/app/build.gradle) | [命令和归档](../../tests/tools/test_milk.py)、[Windows](../../.github/workflows/client.yml)、[Android](../../.github/workflows/android.yml) | **有回归**。同一入口组织宿主配置与 CTest、Windows 客户端和 Android APK，检查打包资源和版本。真实安装与签名验收另行记录。 |
| [ADR-058 分阶段建设无头及跨平台测试](engineering.md#adr-058-分阶段建设无头及跨平台测试) | [无头入口](../../apps/headless/Main.cpp)、[可移植向量](../../tests/portable/Vectors.cpp)、[目标](../../CMakeLists.txt) | [矩阵与模拟执行](../../.github/workflows/headless.yml)、[随机序列与缩减](../../tests/core/PropertyTest.cpp)、[联机故障](../../tests/lan/RecoveryTest.cpp) | **有回归**。宿主与 NDK arm64 共用固定洗牌、协议字节、双人待结算恢复和 256 组伤害与非法指令向量。另以 32 组固定种子交错合法和非法操作，逐步检查重建结果，失败时对保留同类错误的输入序列做删减。QEMU 只执行用户态程序，设备互通与系统生命周期另测。 |

## 编码约束与对象生命周期

| 决策 | 实现或约定 | 验证入口 | 覆盖与缺口 |
| --- | --- | --- | --- |
| [ADR-059 统一排版、命名和语言](engineering.md#adr-059-统一排版命名和语言) | [排版](../../.clang-format)、[静态分析](../../.clang-tidy)、[文件规范](../../.editorconfig) | [仓库检查](../../tools/repository.py)、[无头工作流](../../.github/workflows/headless.yml) | **已配置**。按固定 clang-format 版本检查自主 C++ 文件并排除生成物。[语法树检查](../../tools/complexity.py)识别纯接口并复核 I 前缀。其他标识符与注释语言还需结合静态分析和人工核查。 |
| [ADR-060 以值语义与明确所有者管理资源](engineering.md#adr-060-以值语义与明确所有者管理资源) | [保存流程](../../modules/application/src/Progress.cpp)、[存储队列](../../modules/storage/src/Store.cpp)、[场景](../../modules/presentation/src/Scene.cpp) | [存档测试](../../tests/storage/StoreTest.cpp)、[网络测试](../../tests/network/LinkTest.cpp) | **有回归**。端口独占实现，队列接收值副本，析构时排空或唤醒退出。Axmol 对象的释放顺序与长期占用仍需平台分析。 |
| [ADR-061 长期引用使用强类型 ID](engineering.md#adr-061-长期引用使用强类型-id) | [实体类型](../../modules/core/include/milk/core/BattleTypes.hpp)、[节点身份](../../modules/application/include/milk/application/Run.hpp)、[会话](../../modules/application/include/milk/application/Room.hpp) | [实体校验](../../tests/core/TransactionTest.cpp)、[节点与路线](../../tests/application/StageTest.cpp)、[旧窗口和控制权](../../tests/lan/RecoveryTest.cpp) | **有回归**。角色、敌人、卡牌、动作及地图节点用独立类型。`SessionId`、`CommandId`、`Revision`、`ResourceRevision` 分别表示会话、指令、提交与资源版本，`BranchOrigin` 记录分支来源。对持久化和网络边界的数值转换仍需逐项核对，尤其是失效窗口及接管后的重放。 |
| [ADR-062 按错误性质分类处理](engineering.md#adr-062-按错误性质分类处理) | [动作](../../modules/core/src/battle/Actions.cpp)、[结算](../../modules/core/src/battle/Resolution.cpp)、[存储队列](../../modules/storage/src/Store.cpp) | [事务测试](../../tests/core/TransactionTest.cpp)、[目录测试](../../tests/content/CatalogTest.cpp)、[存档测试](../../tests/storage/StoreTest.cpp) | **有回归**。区分规则拒绝、结算失败和存储错误。核对溢出、错误步骤、损坏载荷和失败事务不发布半份状态。尚未模拟全部系统资源耗尽情形。 |
| [ADR-063 默认只读与不可变发布](engineering.md#adr-063-默认只读与不可变发布) | [目录接口](../../modules/content/include/milk/content/RuleCatalog.hpp)、[逻辑线程](../../modules/viewmodel/src/Client.cpp)、[存储队列](../../modules/storage/src/Store.cpp) | [目录测试](../../tests/content/CatalogTest.cpp)、[存档测试](../../tests/storage/StoreTest.cpp) | **有回归**。已启动战斗保留旧目录，跨线程移交独立消息与快照。仍需线程竞态检测和长时间压力测试。 |
| [ADR-064 局部推导，公开接口显式标型](engineering.md#adr-064-局部推导公开接口显式标型) | [战斗接口](../../modules/core/include/milk/core/Battle.hpp)、[存储接口](../../modules/ports/include/milk/ports/Store.hpp)、[界面契约](../../modules/viewmodel/include/milk/viewmodel/Game.hpp) | [编码规范](../../docs/development/cpp.md)、[无头作业](../../.github/workflows/headless.yml) | **人工核查**。公共签名显式列出值类型、引用和所有权。独立编译发现缺少的直接依赖，局部推导是否清晰仍需审查。 |
| [ADR-065 组合优先与受限多态](engineering.md#adr-065-组合优先与受限多态) | [实体类型](../../modules/core/include/milk/core/BattleTypes.hpp)、[动作](../../modules/core/src/battle/Actions.cpp)、[连接接口](../../modules/ports/include/milk/ports/Link.hpp)、[存储接口](../../modules/ports/include/milk/ports/Store.hpp) | [能力测试](../../tests/core/AbilityTest.cpp)、[双人测试](../../tests/lan/CoopTest.cpp) | **有回归**。领域以有限类型组合步骤，网络和存储通过接口替换。新增原语仍需复核分发、校验与兼容性。 |
| [ADR-066 分级引入 C++20 特性](engineering.md#adr-066-分级引入-c20-特性) | [构建目标](../../CMakeLists.txt)、[随机流](../../modules/core/include/milk/core/Random.hpp)、[字段编解码](../../modules/ports/include/milk/ports/Fields.hpp) | [无头作业](../../.github/workflows/headless.yml)、[Android作业](../../.github/workflows/android.yml) | **人工核查**。业务目标声明 C++20，使用 constexpr、受约束模板等特性。工作流定义不能代替当前提交在全部目标工具链上的结果。 |
| [ADR-067 约束模板与实例化范围](engineering.md#adr-067-约束模板与实例化范围) | [字段编解码](../../modules/ports/include/milk/ports/Fields.hpp)、[兼容校验](../../modules/application/src/Checksum.cpp) | [加牌实验](../../tests/content/VerifyContent.cmake)、[恢复测试](../../tests/application/ArchiveTest.cpp) | **有回归**。编解码区分整数、枚举和可序列化记录，卡牌按数据增加。尚未量化模板实例数量、编译时间和最终二进制成本。 |
| [ADR-068 限制自主宏](engineering.md#adr-068-限制自主宏) | [客户端构建](../../apps/game/CMakeLists.txt)、[装配](../../apps/game/Main.cpp)、[场景](../../modules/presentation/src/Scene.cpp) | [编码规范](../../docs/development/cpp.md)、[静态分析](../../.clang-tidy) | **有回归**。[仓库检查](../../tools/repository.py)按源码检查自主宏前缀，[负例](../../tests/tools/test_milk.py)覆盖未登记前缀。平台开关和第三方适配的实际含义仍需复核。 |
| [ADR-069 禁止全局可变业务状态](engineering.md#adr-069-禁止全局可变业务状态) | [房间](../../modules/application/src/Room.cpp)、[网络队列](../../modules/network/src/Link.cpp)、[存储队列](../../modules/storage/src/Store.cpp) | [双人测试](../../tests/lan/CoopTest.cpp)、[网络测试](../../tests/network/LinkTest.cpp)、[生成测试](../../tests/application/StageTest.cpp) | **有回归**。两个客户端在同一进程保有独立连接和进度，随机流由局内状态持有。没有全仓库全局可变状态的静态证明。 |
| [ADR-070 由 Bootstrap 显式装配](engineering.md#adr-070-由-bootstrap-显式装配) | [装配](../../apps/game/Main.cpp)、[逻辑线程](../../modules/viewmodel/src/Client.cpp)、[保存流程](../../modules/application/src/Progress.cpp) | [双人测试](../../tests/lan/CoopTest.cpp)、[存档测试](../../tests/storage/StoreTest.cpp) | **有回归**。启动入口装配实际连接与存储，失败路径可注入测试端口。操作系统强制终止时不能保证排空工作队列。 |

## 规模、边界与变更审查

| 决策 | 实现或约定 | 验证入口 | 覆盖与缺口 |
| --- | --- | --- | --- |
| [ADR-071 函数复杂度两级审查](engineering.md#adr-071-函数复杂度两级审查) | [规模检查](../../tools/complexity.py)、[编码规范](../../docs/development/cpp.md) | [工具测试](../../tests/tools/test_milk.py)、[结构审查](../development/structure-review.md) | **有回归**。按语法树统计有效行、参数、控制嵌套和圈复杂度。审查报告按函数记录职责、拆分代价和回归依据，新增超限项仍需复核。 |
| [ADR-072 文件规模两级审查](engineering.md#adr-072-文件规模两级审查) | [规模检查](../../tools/complexity.py)、[编码规范](../../docs/development/cpp.md) | [工具测试](../../tests/tools/test_milk.py)、[统一入口](../../tools/milk.py) | **有回归**。按头文件、实现、模板、测试与构建文件分别评估行数，排除生成物。未自动判断大文件是否职责连贯。 |
| [ADR-073 类的职责优先](engineering.md#adr-073-类的职责优先) | [规模检查](../../tools/complexity.py)、[编码规范](../../docs/development/cpp.md) | [工具测试](../../tests/tools/test_milk.py)、[结构审查](../development/structure-review.md) | **有回归**。区分纯数据和服务类型，检查公共方法、成员、构造依赖候选与继承深度。重名类、宏和隐式注入需人工复核。 |
| [ADR-074 物理隔离公共接口](engineering.md#adr-074-物理隔离公共接口) | [构建目标](../../CMakeLists.txt)、[依赖分析](../../tools/dependencies.py)、[依赖清单](../../docs/contracts/modules.json) | [工具测试](../../tests/tools/test_milk.py)、[无头作业](../../.github/workflows/headless.yml) | **有回归**。公共头和私有实现分开，检查跨模块路径及公开头包含私有实现。生成头与装配头单独声明，条件编译下的可见性另看目标构建。 |
| [ADR-075 按语义选择通信方式](engineering.md#adr-075-按语义选择通信方式) | [房间](../../modules/application/src/Room.cpp)、[逻辑线程](../../modules/viewmodel/src/Client.cpp)、[连接接口](../../modules/ports/include/milk/ports/Link.hpp)、[存储接口](../../modules/ports/include/milk/ports/Store.hpp) | [双人测试](../../tests/lan/CoopTest.cpp)、[网络测试](../../tests/network/LinkTest.cpp)、[存档测试](../../tests/storage/StoreTest.cpp) | **有回归**。本地经命令、队列及快照交接，设备间通过协议，持久化返回事务结果。回环测试不代表无线丢包、系统暂停和跨设备时序。 |
| [ADR-076 通过下沉契约消除循环依赖](engineering.md#adr-076-通过下沉契约消除循环依赖) | [伤害](../../modules/core/src/effect/Damage.cpp)、[结算](../../modules/core/src/battle/Resolution.cpp)、[依赖清单](../../docs/contracts/modules.json) | [能力测试](../../tests/core/AbilityTest.cpp)、[工具测试](../../tests/tools/test_milk.py) | **有回归**。伤害计算返回结果，由战斗结算调度后续反应。负例检查效果层反向包含战斗层的违规。其他尚未独立落地的子系统仍按目标清单规划。 |
| [ADR-077 对照目标与实际依赖](engineering.md#adr-077-对照目标与实际依赖) | [依赖清单](../../docs/contracts/modules.json)、[依赖分析](../../tools/dependencies.py)、[统一入口](../../tools/milk.py) | [工具测试](../../tests/tools/test_milk.py)、[模块契约](../../docs/components.md) | **有回归**。目标图、源码直接引用图和可选 CMake 配置图分开。测试覆盖依赖环、私有头、越权边、传递边和缺失构建数据。值类型语义需人工确认。 |
| [ADR-078 按变更影响管理 Agent 工作](engineering.md#adr-078-按变更影响管理-agent-工作) | [协作](../../AGENTS.md)、[文档协作](../../docs/AGENTS.md)、[统一入口](../../tools/milk.py) | [影响分析](../../tests/tools/test_milk.py)、[目录约定](../../modules/AGENTS.md) | **有回归**。反向依赖分析列出调用方、相关契约和计划，未知改动扩大验证范围。提交者复核实际代码、文档与回归证据是否同步。 |

## 仓库治理和发布

| 决策 | 实现或约定 | 验证入口 | 覆盖与缺口 |
| --- | --- | --- | --- |
| [ADR-079 分组记录决策](governance.md#adr-079-分组记录决策) | [索引](../../docs/adr/README.md)、[决策原文](../../docs/adr/engineering.md)、[治理原文](../../docs/adr/governance.md) | [导航](../../docs/index.md)、[文档协作](../../docs/AGENTS.md) | **有回归**。[仓库检查](../../tools/repository.py)核对每个编号的原文、索引和覆盖表及文档锚点。替代关系和契约含义仍需人工确认。 |
| [ADR-080 单份模型源与可读预览](governance.md#adr-080-单份模型源与可读预览) | [图册](../../docs/models/README.md)、[内核图](../../docs/models/core.mmd)、[组件图](../../docs/models/components.puml) | [内核预览](../../docs/models/rendered/core.svg)、[组件预览](../../docs/models/rendered/components.svg) | **有回归**。[仓库检查](../../tools/repository.py)复核图源和 SVG 一一对应、XML 可读性、脚本及外部引用。自动提取的工程图另存于构建目录，仍需逐图确认布局、文字及箭头。 |
| [ADR-081 结构化提交与中文说明](governance.md#adr-081-结构化提交与中文说明) | [仓库治理](../../docs/github.md)、[贡献说明](../../CONTRIBUTING.md) | [外部PR模板](../../.github/pull_request_template.md)、[变更记录](../../CHANGELOG.md) | **有回归**。[摘要检查](../../tools/repository.py)和[正反例](../../tests/tools/test_milk.py)校验英文类型、模块及中文摘要。提交者核对实际差异和范围，脚本不修改 Git 历史。 |
| [ADR-082 分级验证](governance.md#adr-082-分级验证) | [统一入口](../../tools/milk.py)、[测试矩阵](../../docs/development/testing.md) | [工具测试](../../tests/tools/test_milk.py)、[无头作业](../../.github/workflows/headless.yml) | **有回归**。按影响生成计划，提供全量与发布前范围。工作流配置每周宿主矩阵、结构扫描和 NDK 向量模拟执行。设备与发布前检查按计划独立验收。 |
| [ADR-083 最新摘要和独立归档](governance.md#adr-083-最新摘要和独立归档) | [验证摘要](../../docs/evidence.md)、[发布](../../docs/releases/README.md) | [Windows作业](../../.github/workflows/client.yml)、[Android作业](../../.github/workflows/android.yml)、[变更记录](../../CHANGELOG.md) | **已配置**。仓库保留最新摘要，工作流分别归档审查报告、构建信息与临时产物。工作流附件有保留期限，正式发布时另行归档版本验证证据。 |
| [ADR-084 日历版本与构建号](governance.md#adr-084-日历版本与构建号) | [统一入口](../../tools/milk.py)、[打包](../../tools/build.py)、[Gradle](../../platform/android/app/build.gradle) | [工具测试](../../tests/tools/test_milk.py)、[Windows](../../.github/workflows/client.yml)、[Android](../../.github/workflows/android.yml) | **有回归**。按本月标签计算下一修订，CI 同源提交与尝试次数产生一致的开发编号。两端保留构建信息，Android 另写包版本。正式发布按完整历史分配独立递增的构建号。 |
| [ADR-085 按影响范围读取文档](governance.md#adr-085-按影响范围读取文档) | [根约定](../../AGENTS.md)、[业务模块](../../modules/AGENTS.md)、[测试](../../tests/AGENTS.md)、[工具](../../tools/AGENTS.md)、[文档](../AGENTS.md) | [影响分析](../../tools/milk.py)、[工具测试](../../tests/tools/test_milk.py) | **有回归**。按修改路径、受影响目标和调用方生成阅读清单。仍由开发者判断是否完整理解相关语义。 |

## 正式发布的边界

上述构建和检查用于开发验证。[正式发布](../releases/README.md)是未来由 Owner 单独发起的外部操作，包含最终编号、签名、设备验收、版本归档、创建标签和上传附件。日常提交、工作流执行和生成本地清单都不会触发这些操作。
