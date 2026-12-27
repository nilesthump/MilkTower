# 构建拓扑与仓库规划

[模块定义](../components.md) · [编码规范](cpp.md) · [验证矩阵](testing.md)

## 运行第一场无头战斗

准备 CMake 3.24 以上、支持 C++20 的编译器和宿主构建工具。在根目录运行以下命令。Windows 可用 Visual Studio 2022 的 C++ 桌面工具，Linux 可用 GCC 和 Make。

```sh
cmake --preset debug
cmake --build --preset debug --parallel 3
cmake --build --preset debug --target all_verify_interface_header_sets
ctest --preset debug
ctest --preset debug -V -R MilkHeadless
```

最后一条显示两场战斗的逐击输出。先跑单角色攻击、敌方还击、下一回合补牌取胜，再跑双角色逆序登记、回费和同回合第二轮取胜。把预设名换成 `release` 可重复验证发布配置。测试通过 CTest 调用，各生成器无需手动查找可执行文件。

| 目标 | 使用方式 |
| --- | --- |
| [MilkCore](../../modules/core/include/milk/core/Battle.hpp) | 只依赖 C++20 标准库。声明和状态见[领域类型](../../modules/core/include/milk/core/BattleTypes.hpp) |
| [MilkContent](../../modules/content/include/milk/content/RuleCatalog.hpp) | 读取并编译 JSON，私有依赖 nlohmann/json 3.12.0，向外提供只读目录 |
| [MilkHeadless](../../apps/headless/Main.cpp) | 通过 MilkContent 提供卡牌给 MilkCore，支持本机交互和脚本运行，不依赖 Axmol 和网络 |
| MilkContentTests | 目录加载、严格校验、原子替换、旧对局隔离 |
| MilkCoreTests | 使用 GoogleTest 1.15.2。可指定本地源码、使用匹配版本的 GTest CMake 包，或由 FetchContent 按[固定提交](../../CMakeLists.txt)拉取源码 |

从仓库根目录运行 `build/debug/MilkHeadless --play`。Visual Studio 对应路径为 `build/debug/Debug/MilkHeadless.exe`。默认读取工作目录下的 `content/cards`，找不到时再查可执行文件旁的同名路径。可用 `MilkHeadless --catalog DIR --list` 指定目录，`--list` 可换为 `--try 101`、`--play` 或 `--demo`。两场固定示例依赖基础牌 1、2、3，其他模式不依赖这些 ID。

`ctest --preset debug -V -R JsonOnly` 可复核[加牌实验](../gameplay/README.md)。用 `cmake --install build/debug --config Debug --prefix build/console` 复制程序、许可和当前卡牌到独立目录。修改安装目录里的 JSON 立即适用于下次启动。

首次配置会查找已安装的匹配版 nlohmann/json，缺少时下载并校验固定源码包。离线配置需预装相同版本或加 `-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=本地绝对路径` 指向解压后的源码根目录。运行时无需下载依赖。

测试若无法访问 GitHub，配置命令另附 `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=本地绝对路径`，指向对应版本的 GoogleTest 源码根目录。以下命令关闭测试，不引入 GoogleTest。

```sh
cmake -S . -B build/offline -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/offline --config Release --target MilkHeadless
```

单配置生成器运行 `build/offline/MilkHeadless`，Visual Studio 运行 `build/offline/Release/MilkHeadless.exe`。当前没有图形客户端、Gradle 工程或安装包。

## 目录职责

| 当前入口 | 用途 |
| --- | --- |
| 根目录 README、AGENTS、CONTRIBUTING、CHANGELOG | 状态、协作和版本变更 |
| 根目录格式配置 | LF、缩进、C++20 排版与标识符检查起点 |
| .github | 问题反馈、外部 PR 模板、Windows 与 Linux 回归、Android arm64 交叉编译和临时 Windows 试玩包 |
| docs/architecture、docs/contracts、docs/models | 行为设计、接口与模型源文件 |
| docs/adr、docs/development、docs/gameplay、docs/releases | 决策、工程规范、规则案例与发布 |

下面列出目标布局。已建立 modules/core、modules/content、apps/headless、tests/core、tests/content 和 content/cards，其余目录随实现引入。

| 计划路径 | 规划职责 |
| --- | --- |
| modules/core | 规则、战斗、节点、效果与随机流 |
| modules/ports、modules/application | 应用契约、会话与状态投影 |
| modules/content、modules/network、modules/persistence | 三组外部适配器 |
| modules/viewmodel、modules/presentation | 纯 C++ 表现逻辑、Axmol 场景与组件 |
| schemas/network、schemas/save | 独立版本的网络与存档定义 |
| apps/game、apps/headless | 正式启动入口、无图形验证入口 |
| platform/windows、platform/android | 生命周期、系统输入、窗口、平台打包 |
| content、assets | 声明式规则与独立外观、音效、本地化包 |
| cmake、tools、tests、third_party | 依赖、构建入口、验收与外部依赖定位 |

业务模块的公开头文件只来自自身 include 目录。内部实现和测试替身不向其他模块传播。目标名、受限的值类型引用和库依赖见[机器可读清单](../contracts/modules.json)。

## 一套目标图，两套平台入口

| 阶段 | Windows | Android |
| --- | --- | --- |
| 统一入口 | 解析平台、配置和任务，准备锁定依赖 | 共用入口，额外选择 Android 工具链与 ABI |
| 平台驱动 | CMake Presets 与 MSVC | Gradle 驱动 NDK Clang 和公共 CMake 目标 |
| 目标 | 桌面启动入口与共用模块 | Android 宿主、原生库、资源与生命周期适配 |
| 验证 | 无头、安装启动、单机与 LAN | 设备安装、触摸、切后台与 LAN |

Axmol 拟通过子模块锁定到具体提交。其余依赖统一在 CMake 管理，优先使用锁定来源的 FetchContent 及本地缓存。确认双端最小构建后再冻结具体版本。开发机的 protoc 由构建机运行，生成的文件进入构建目录。Android 链接目标平台的 Protobuf 运行库，禁止把构建机二进制当成目标库。分别检查网络与存档协议的生成、链接和版本兼容性。

无图形入口应能只装配最小规则环境。用假时钟、内存存档端口与本地消息队列验证会话。真实 Asio、SQLite 和跨设备测试另行装配，不允许测试替身结果冒充平台联调。

## 工具配置与验收顺序

- 根目录 .editorconfig、.gitattributes、.clang-format 和 .clang-tidy 约定首版格式。基线配置验证工具为 clang-format 19.1.7、clang-tidy 19.1.0。二者不替代[人工审查规则](cpp.md)。例如公共数据字段与类的职责区分、include 分组和纯抽象接口语义仍需审查。
- 对自主维护的相关文件执行格式、命名、依赖与头文件独立编译检查。第三方与生成文件跳过。CMake 及数据文件的格式工具在接入时锁定版本。
- 优先验证无头规则、双端工具链和平台生命周期，再验收联机和存档故障场景。构建入口统一收集平台原始错误和测试结果，禁止把未执行的步骤标记为通过。
