# 构建拓扑与仓库规划

网络模块从固定 SHA-256 的源码归档取得 standalone Asio 1.30.2。离线配置传入 FETCHCONTENT_SOURCE_DIR_ASIO 指向包含 asio/include 的源码根目录。

[模块定义](../components.md) · [编码规范](cpp.md) · [验证矩阵](testing.md)

## 构建图形客户端

直接试玩可从 [Windows 图形构建](https://github.com/nilesthump/MilkTower/actions/workflows/client.yml)与 [Android 构建](https://github.com/nilesthump/MilkTower/actions/workflows/android.yml)选择成功的主分支运行。暂未发布正式安装包。Android 使用临时调试签名，不保证不同构建可以覆盖安装。

[图形 CMake 入口](../../apps/game/CMakeLists.txt)使用 Axmol v2.11.9。两个工作流均单独检出引擎提交 `ffa7db8ef47ec1c256967849185c7441b903c0fa`。准备 PowerShell 7、Git、CMake 3.31 或以上，以及 [axslcc 1.14.0](https://github.com/axmolengine/axslcc/releases/tag/v1.14.0)。按工作流对应的 SHA-256 核验压缩包，将工具解压到引擎的 `tools/external/axslcc/`。首次配置还需要下载 Axmol 依赖。

### Windows x64

用 Visual Studio 2022 的 C++ 桌面工具。在 PowerShell 中设置 `AX_ROOT` 为引擎源码根目录，在本仓库根目录执行以下命令。

```powershell
cmake -S apps/game -B build/client -G "Visual Studio 17 2022" -A x64 "-DAX_ROOT=$env:AX_ROOT"
cmake --build build/client --config Release --target MilkTower --parallel 4
& ./build/client/bin/MilkTower/Release/MilkTower.exe
```

部署时须带上同目录 DLL、`assets`、`content` 和着色器 `axslc`。引擎开发目录中的着色器可能是目录链接，打包时使用 `build/client/runtime/axslc` 的实际内容。Linux 只用来验证渲染，详见[虚拟显示器抓帧](../../.github/workflows/client.yml)。

### Android arm64

使用 JDK 17、Android SDK 36、Build Tools 36.0.0、NDK 27.3.13750724、CMake 3.31.5，设置 `ANDROID_HOME` 和 `AX_ROOT`。在 Linux 上调用引擎自带的 Gradle Wrapper。

```sh
"$AX_ROOT/templates/common/proj.android/gradlew" -p platform/android --max-workers=3 :app:assembleDebug
```

生成文件在 `platform/android/app/build/outputs/apk/debug/app-debug.apk`。Gradle 合并 JSON、素材与着色器。启动时 [TowerActivity](../../platform/android/app/src/main/java/io/github/nilesthump/milktower/TowerActivity.java) 将包内规则复制到应用专属目录，C++ 不需要直接枚举压缩资源。

### 代码与资源

| 入口 | 职责 |
| --- | --- |
| [MilkApplication](../../modules/application/include/milk/application/Run.hpp) | 单人选路、战斗、休息、战后选牌与终局 |
| [MilkViewModel](../../modules/viewmodel/include/milk/viewmodel/Game.hpp) | 鼠标与触摸共用的命中区、手牌转盘、牌堆翻页和画面内容 |
| [MilkPresentation](../../modules/presentation/src/Scene.cpp) | Axmol 节点、图集取样、坐标转换、输入监听 |
| [MilkTower](../../apps/game/Main.cpp) | 桌面入口和 Android JNI，装配目录及地图。MilkTowerSetup 单独编译地图装配，供测试与客户端共用 |
| [资源来源](../../assets/README.md) | 贴图、字体、许可与扩展约定 |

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

单配置生成器运行 `build/offline/MilkHeadless`，Visual Studio 运行 `build/offline/Release/MilkHeadless.exe`。无头验证不需要下载 Axmol。

## 目录职责

| 当前入口 | 用途 |
| --- | --- |
| 根目录 README、AGENTS、CONTRIBUTING、CHANGELOG | 状态、协作和版本变更 |
| 根目录格式配置 | LF、缩进、C++20 排版与标识符检查起点 |
| .github | 问题反馈、外部 PR 模板、Windows 与 Linux 回归、Android arm64 APK、Linux 抓帧和临时 Windows 试玩包 |
| docs/architecture、docs/contracts、docs/models | 行为设计、接口与模型源文件 |
| docs/adr、docs/development、docs/gameplay、docs/releases | 决策、工程规范、规则案例与发布 |

下面列出目标布局。图形客户端、内容装配、单机会话、无头验证已引入。网络、协议和存档部分随实现补齐。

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

Axmol 由工作流按具体提交锁定。其余依赖统一在 CMake 管理，优先使用锁定来源的 FetchContent 及本地缓存。开发机的 protoc 由构建机运行，生成的文件进入构建目录。Android 链接目标平台的 Protobuf 运行库，禁止把构建机二进制当成目标库。分别检查网络与存档协议的生成、链接和版本兼容性。

无图形入口应能只装配最小规则环境。用假时钟、内存存档端口与本地消息队列验证会话。真实 Asio、SQLite 和跨设备测试另行装配，不允许测试替身结果冒充平台联调。

## 工具配置与验收顺序

- 根目录 .editorconfig、.gitattributes、.clang-format 和 .clang-tidy 约定首版格式。基线配置验证工具为 clang-format 19.1.7、clang-tidy 19.1.0。二者不替代[人工审查规则](cpp.md)。例如公共数据字段与类的职责区分、include 分组和纯抽象接口语义仍需审查。
- 对自主维护的相关文件执行格式、命名、依赖与头文件独立编译检查。第三方与生成文件跳过。CMake 及数据文件的格式工具在接入时锁定版本。
- 优先验证无头规则、双端工具链和平台生命周期，再验收联机和存档故障场景。构建入口统一收集平台原始错误和测试结果，禁止把未执行的步骤标记为通过。
