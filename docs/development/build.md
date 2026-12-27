# 构建拓扑与仓库规划

[模块定义](../components.md) · [编码规范](cpp.md) · [验证矩阵](testing.md)

**状态**　这是工程设计。仓库目前还没有 CMake 工程、Gradle 工程、引擎子模块或可执行测试，本文不提供未经验证的构建命令。

## 目录职责

| 当前入口 | 用途 |
| --- | --- |
| 根目录 README、AGENTS、CONTRIBUTING、CHANGELOG | 状态、协作和版本变更 |
| 根目录格式配置 | LF、缩进、C++20 排版与标识符检查起点 |
| .github | 问题反馈、改进建议、外部 PR 模板 |
| docs/architecture、docs/contracts、docs/models | 行为设计、接口与模型源文件 |
| docs/adr、docs/development、docs/gameplay、docs/releases | 决策、工程规范、规则案例与发布 |

下面是按依赖边界规划的后续目录。首次实现对应职责时建立，没有空壳目标。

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
- 仓库有自主源码后，仅对相关文件执行格式、命名、依赖与头文件独立编译检查。第三方与生成文件跳过。CMake 及数据文件的格式工具在接入时锁定版本。
- 优先验证无头规则、双端工具链和平台生命周期，再验收联机和存档故障场景。构建入口统一收集平台原始错误和测试结果，禁止把未执行的步骤标记为通过。
