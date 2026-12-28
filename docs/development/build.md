# 构建、打包和工程检查

[模块定义](../components.md) · [编码规范](cpp.md) · [验证矩阵](testing.md) · [发布编号](../releases/README.md)

## 统一入口

在仓库根目录使用 Python 3.10 或以上和 Git。构建脚本调用本机的 [CMake 宿主预设](../../CMakePresets.json)、[Windows 图形预设](../../apps/game/CMakePresets.json)或 Axmol 的 Gradle Wrapper。先按下文准备目标平台工具链。无头构建不需要 Axmol。

```sh
python tools/milk.py build headless --config debug
python tools/milk.py build windows --config release
python tools/milk.py build android --config debug
```

| 选项 | 行为 |
| --- | --- |
| `--dry-run` | 只打印命令和工作目录，便于在其他系统复核参数 |
| `--configure-only` | CMake 只配置工程和生成 File API 数据，Android 只列出应用任务 |
| `--jobs 3` | 控制 CMake 并行度或 Gradle 最大工作线程数 |
| `--build-dir DIR`、`-DKEY=VALUE` | 覆盖 CMake 构建目录或传入本地依赖路径。Android 由 Gradle 管理 |
| `--ax-root DIR` | 指定 Axmol 检出目录。默认依次读取 `AX_ROOT` 和 `build/axmol`，校验引擎提交 |

完整无头流程编译全部启用的测试目标、独立验证公开头并调用 CTest。图形流程编译对应的客户端。脚本保留平台原始输出，任一步失败返回非零状态，已执行的步骤与返回码记录在构建目录的 `milk-build.json`。默认目录分别为 `build/debug` 或 `build/release`、`build/client`、`build/android`。平台实机验证另行记录。

### 版本和本地归档

仅在 Owner 明确要求沿用预览编号、向 main 推送重建时，提交末尾可单独写一行 `Rebuild-Preview: v2026.12.0+1701`。双端 CI 读取同一版本与构建号，使用提交哈希区分产物。此例外不适用于正式发布或覆盖本地归档。

`python tools/milk.py version` 依据上海时区和**本地已知标签**给出当月下一修订建议，可用 `--month YYYY.MM` 指定月份。每月从 0 开始。浅克隆、缺少历史标签或只保留部分产物时，需先核对完整发布记录和既有构建号。以下参数只示范相同源提交的双端编号，不代表已经发布。

```sh
python tools/milk.py build windows --config release --package --version v2026.12.0 --number 101
python tools/milk.py build android --config debug --package --version v2026.12.0 --number 101
```

归档位于 `build/packages/<版本>/<构建号>/<平台>-<配置>/`，包含 ZIP 或 APK 及记录 Git 提交、平台、配置和 SHA-256 的 `manifest.json`。Windows 使用文件名和清单标识版本，Android 还将相同值写入 `versionName` 和 `versionCode`。Android 未传版本时沿用开发配置。脚本核对本机清单，允许同一源提交同一版本的不同平台共用构建号，拒绝复用已有目标目录、回退或将同一构建号分给另一版本或提交。重建同一配置需提高构建号。跨主机、清理缓存后的编号由发布记录统一约束。

本地归档不创建 Git 标签、不上传，也不执行正式签名。Android Debug 仍使用调试签名，Release 需单独核对签名。发布前依照[发布复核](../releases/README.md)检查源码状态、版本、许可及实机验收结果。

### 开发构建与自动化

[无头工作流](../../.github/workflows/headless.yml)在 Windows、Linux 的 Debug 与 Release 组合中运行统一入口。Linux Debug 另执行工程工具回归，生成源码、目标、配置三类依赖图及规模报告。每周六 UTC 20 时 17 分额外运行该工作流。Windows 和 Android 的图形构建分别调用统一入口，保留原有的包内资源、JNI、签名和着色器检查。

CI 使用 `--ci` 和完整 Git 历史，从提交时间的上海月份及已合并标签计算开发版候选版本。开发构建号采用第一父链提交数乘 100 再加本次工作流尝试号。相同提交和相同尝试号在两端得到相同编号，重跑同一作业会增加尝试号。新建工作流再次处理同一提交时可通过 `runId` 区分。主线开发编号不作为跨分支或正式发布的唯一计数器。构建信息记录配置、源码提交、版本、构建号及运行身份。Windows 包内保留 `milk-build.json`，Android 将构建信息随 APK 一同归档。

[可移植向量](../../tests/portable/Vectors.cpp)不依赖 GoogleTest。固定种子核对洗牌、大小端与协议字节，在双人战斗中恢复已抽牌的待结算动作，再比较逐击事件、生命和回费。另有 256 组伤害、护盾、格挡和非法目标回滚属性检查。宿主的[多步属性测试](../../tests/core/PropertyTest.cpp)再按 32 个固定种子生成每组最多 96 次混合指令，逐条检查非法输入无副作用和读档前后状态、事件相同。失败时先按块再逐条删除操作，保留可重现同类错误的最短局部序列，输出种子和保留的原始下标。宿主 CTest 用例名为 `Portable.Vectors`。在配置好 NDK 和 QEMU 的 Linux 宿主可单独运行 Android 向量。

```sh
cmake -S . -B build/android-vectors \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DMILK_BUILD_VECTORS=ON
cmake --build build/android-vectors --target MilkVectorTests --parallel 3
qemu-aarch64 build/android-vectors/MilkVectorTests
```

该步骤执行真实 NDK 静态 ELF 里的游戏逻辑。它不启动 Android 系统或 Axmol，也不覆盖设备网络与触屏。

### 按影响选择验证

```sh
python tools/milk.py impact --base HEAD
python tools/milk.py impact --path modules/core/src/battle/Battle.cpp
python tools/milk.py impact --scope full
python tools/milk.py impact --scope release
```

`impact` 输出 JSON 计划，`read` 根据变化路径和依赖链列出相关目录指南、契约与设计。默认覆盖基准提交到当前工作区的改动和未跟踪文件，可重复指定 `--path` 复核局部影响。脚本按调用方向反推受影响目标，遇到未知路径、依赖违规时扩大到全量。仅文档改动保留文档和架构复核。定期全量使用 `full`，发布前使用 `release` 加入签名、安装、旧档和跨设备联机验收。计划的 `executed` 为空，执行记录由真实构建、测试和人工验收提供。

## 工程审查

```sh
python tools/milk.py check --dependencies-only
python -m pip install -r tools/requirements.txt
python tools/milk.py check --build-dir build/debug
python tools/milk.py audit --format
python tools/milk.py audit --subject "test(core): 增加战斗恢复属性测试"
python -B -m unittest discover -s tests/tools
```

构建和依赖分析只使用 Python 标准库。完整审查和工具回归额外使用[固定版本的 Tree-sitter、C++ 语法包和 clang-format](../../tools/requirements.txt)。`--build-dir` 需要先用统一入口配置过的目录，也可省略。完整检查还会识别无实例字段、所有业务方法均为纯虚函数的接口，核对其 I 前缀。脚本把目标清单、源码实际引用与构建配置证据分开，详见[读图约定](../components.md)。报告默认放在 `build/review`，可用 `--output DIR` 修改。

`audit` 使用标准库检查本地 Markdown 直接链接、标题锚点、ADR 原文与覆盖记录、源图和 SVG 的配对以及自主宏前缀。结果以 JSON 输出。传入 `--format` 会额外检查排版，需把安装的 clang-format 19.1.7 加入 PATH。传入 `--subject` 可复核一条待提交摘要，不读取或改动提交历史。图源实际内容和渲染图的一致性仍需人工对照。

[规模审查](cpp.md)按文件物理行、函数体有效行、控制嵌套、圈复杂度、参数和业务类指标报告。有效行忽略注释和独立的大括号、分号。圈复杂度从 1 开始，按条件、循环、非默认 case、catch、三元表达式和短路逻辑递增。静态表和生成代码不作为普通函数统计。无业务方法的纯数据类型单列。类的构造参数经排除明显的标量、字符串及自身后计作注入候选，继承深度按工程内可识别的基类名估算。模板、宏、语法树错误和依赖语义需要人工复核。

依赖越界和环路导致非零退出。复杂度达到建议值时列入建议审查，超过强制值时列入强制审查。`--strict-review` 可让存在强制审查项的检查也返回非零。保留高复杂度实现时需记录职责、拆分代价及验证依据，见[本轮结构审查](structure-review.md)。普通模式成功只表明扫描完成且没有发现依赖违规。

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

准备 CMake 3.24 以上、C 编译器、支持 C++20 的编译器和宿主构建工具。在根目录运行以下命令。Windows 可用 Visual Studio 2022 的 C++ 桌面工具，Linux 可用 GCC 和 Make。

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

源码、契约和工程工具的实际位置如下。

| 路径 | 职责 |
| --- | --- |
| modules/core | 规则、战斗、节点、效果与随机流 |
| modules/ports、modules/application | 应用契约、会话与状态投影 |
| modules/content、modules/network、modules/storage | 三组外部适配器 |
| modules/viewmodel、modules/presentation | 纯 C++ 表现逻辑、Axmol 场景与组件 |
| modules/protocol、modules/storage/schema | 独立版本的网络与存档定义 |
| apps/game、apps/headless | 正式启动入口、无图形验证入口 |
| apps/game、platform/android | 生命周期、系统输入、窗口、平台打包 |
| content、assets | 声明式规则与独立外观、音效、本地化包 |
| tools、tests、third_party | 依赖、构建入口、验收与外部依赖定位 |

业务模块的公开头文件只来自自身 include 目录。内部实现和测试替身不向其他模块传播。目标名、受限的值类型引用和库依赖见[机器可读清单](../contracts/modules.json)。

## 一套目标图，两套平台入口

| 阶段 | Windows | Android |
| --- | --- | --- |
| 统一入口 | 解析平台、配置和任务，准备锁定依赖 | 共用入口，额外选择 Android 工具链与 ABI |
| 平台驱动 | CMake Presets 与 MSVC | Gradle 驱动 NDK Clang 和公共 CMake 目标 |
| 目标 | 桌面启动入口与共用模块 | Android 宿主、原生库、资源与生命周期适配 |
| 验证 | 无头、安装启动、单机与 LAN | 设备安装、触摸、切后台与 LAN |

### 依赖锁定与离线配置

Axmol 独立锁定。其余依赖由 CMake FetchContent 管理，首次配置即需解析这些来源，包括只编译无头目标的配置。离线时除前述 JSON 和测试依赖外，还需指定下列解压源码根目录。工具入口可重复传入 `-D变量名=绝对路径`。

| 来源 | CMake 缓存变量 | 复核方式 |
| --- | --- | --- |
| standalone Asio 1.30.2 | `FETCHCONTENT_SOURCE_DIR_ASIO` | 根目录含 `asio/include`，见[网络目标](../../modules/network/CMakeLists.txt) |
| SQLite 3.50.4 | `FETCHCONTENT_SOURCE_DIR_SQLITE3` | 官方 amalgamation 根目录，另核对 sqlite3.c 与 sqlite3.h 两份文件的 SHA-256 |
| nanopb 0.4.9.1 | `FETCHCONTENT_SOURCE_DIR_NANOPB` | 根目录含 pb_common.c、pb_encode.c 和 pb_decode.c，见[存档目标](../../modules/storage/CMakeLists.txt) |

[网络字段契约](../../modules/protocol/room.proto)与[存档信封](../../modules/storage/schema/Checkpoint.proto)独立演进。两组生成文件随仓库保留。网络运行时执行封闭字段校验，网络生成类型只用于[双向互读测试](../../tests/network/InteropTest.cpp)。Windows 和 Android 均编译目标平台的 C 运行库，构建过程无需运行目标平台工具。

变更协议时，在开发机准备 nanopb 0.4.9.1 生成器和 protoc。分别在下列目录生成代码，核对同名 options、字段号和生成差异，按仓库约定移除文件末尾多余空行。

| 工作目录 | 命令 |
| --- | --- |
| `modules/protocol` | `python <nanopb目录>/generator/nanopb_generator.py -Dgenerated room.proto` |
| `modules/storage/schema` | `python <nanopb目录>/generator/nanopb_generator.py -D../generated Checkpoint.proto` |

无图形入口应能只装配最小规则环境。用假时钟、内存存档端口与本地消息队列验证会话。真实 Asio、SQLite 和跨设备测试另行装配，不允许测试替身结果冒充平台联调。

## 工具配置与验收顺序

- 根目录 .editorconfig、.gitattributes、.clang-format 和 .clang-tidy 约定首版格式。基线配置验证工具为 clang-format 19.1.7、clang-tidy 19.1.0。二者不替代[人工审查规则](cpp.md)。例如公共数据字段与类的职责区分、include 分组和纯抽象接口语义仍需审查。
- 对自主维护的相关文件执行格式、命名、依赖与头文件独立编译检查。第三方与生成文件跳过。CMake 及数据文件的格式工具在接入时锁定版本。
- 优先验证无头规则、双端工具链和平台生命周期，再验收联机和存档故障场景。构建入口统一收集平台原始错误和测试结果，禁止把未执行的步骤标记为通过。
