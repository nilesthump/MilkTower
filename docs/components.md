# 模块及依赖方向

MilkPorts 隔离连接、操作意图与存储。MilkNetwork 的独立线程负责 Asio 收发，MilkApplication 的 Room 校验提交，MilkPersistence 在独立队列写入完整快照。MilkViewModel 交接命令和界面状态。

[总体架构](architecture.md) · [目标依赖清单](contracts/modules.json) · [命令与执行契约](contracts/session.md) · [工程规划](development/build.md)

## 从构建目标看边界

![核心、应用、表现和基础设施的主要编译期依赖](models/rendered/components.svg)

[组件图源](models/components.puml)。箭头指向编译时依赖的目标。图中省略启动装配、按需使用的公开值类型和第三方库。所有允许的直接依赖以机器可读清单为准。

| 目标 | 拥有的职责 | 对外输出与约束 |
| --- | --- | --- |
| MilkCore | 本局规则、随机流、候选变更、卡牌、触发、地图 | 领域查询、已提交事实、动作结果。只依赖标准库 |
| MilkPorts | 由应用层定义网络、存储、规则加载等接口 | 仅接口目标，没有进程、线程或全局注册表。参数只出现领域值或应用契约 |
| MilkApplication | 会话、身份、窗口、控制权、队列、投影、节点确认 | 公开命令入口与只读查询。通过端口请求外部服务，不依赖具体实现 |
| MilkContent | JSON 解析、引用校验、编译为只读目录 | 生成受核心类型约束的规则目录，隔离 JSON 库 |
| MilkNetwork | UDP 发现、TCP 会话、帧边界、协议映射 | 交付应用消息，网络回调不得直接修改游戏状态 |
| MilkProtocol | 网络 Protobuf 定义及生成物 | 限网络适配器内使用 |
| MilkPersistence | 存档组装、SQLite 事务、迁移及副本保存 | 接收不可变快照，按检查点身份回报结果 |
| MilkSaveSchema | 存档 Protobuf 定义及生成物 | 限持久化适配器内使用。通过应用端口传递副本载荷，网络层不解析存档字段 |
| MilkViewModel | 投影、选择与焦点等交互状态、输入许可 | 纯 C++20。可引用公开值类型，通过应用入口请求变更 |
| MilkClientPlan | 可独立测试的表现、资源声明与更新面板 | 读取客户端 JSON 和界面投影，不依赖 Axmol |
| MilkPresentation | Axmol 场景栈、组件、输入、动画、资源与上传 | 只经 ViewModel 访问游戏，不调用战斗或数据库 |
| MilkTowerSetup | 地图及规则包装配 | 向客户端和测试提供相同的内容装配入口 |
| MilkTower | 双端平台入口、更新清单读取和 Bootstrap | 构造具体服务、装配依赖，退出时按依赖关系释放 |
| MilkHeadless | 无图形驱动、场景复现与测试装配 | 无 Axmol。最小运行仅需领域和规则输入，按测试需要接入其他模块 |

**依赖倒置示例**。逻辑线程要求保存时，MilkApplication 持有 MilkPorts 中的存档接口。启动入口将实现该接口的 MilkPersistence 实例注入。调用流从应用到存储，编译时依赖从两侧指向端口。测试可以替换为故意失败的存储实现，观察节点是否被错误放行。

## 领域内核内部

![领域内部主要依赖以及共享规则层](models/rendered/core.svg)

[内核依赖图源](models/core.mmd)。图中合并了事件与奖励，省略多数对基础值类型的依赖。战斗直接使用确定性随机流处理牌序和目标抽取。它们先留在同一构建目标内，以内部目录区分。

| 子系统 | 接受 | 产生 | 不得依赖 |
| --- | --- | --- | --- |
| Run | 进度与节点结果 | 阶段转换与后续输入需求 | 页面栈、网络计时 |
| Adventure | 已提交的选路或节点交互 | 地图更新、遭遇描述、待应用奖励 | 具体战斗执行器 |
| Battle | 动作、待响应选择、战斗上下文 | 规范化步骤、排序和战果 | 地图模板、显示时长 |
| Effect | 明确来源、目标、声明及候选状态 | 逐项结果、变更、事件 | 反向调用 Battle |
| Rules | 公开的状态值、效果参数 | 合法性、基础数值运算和条件结果 | 具体卡牌、外部库 |
| DomainModel 与 Random | 领域数据、种子、游标 | 状态载体与可复现随机序列 | 所有上层调度器 |

战斗结果由 Run 交给节点流程。效果产生事实后，结算器组织触发检查和下一步执行。两处回传都不需要底层反向包含上层头文件。

## 如何读依赖清单

- `allow` 是工程内允许直接依赖的目标，`libraries` 是可直接使用的第三方依赖。未列出的边默认不开放。C++ 标准库和平台启动工具链不在三方包清单内。
- `publicValuesOnly` 把部分边限制到公开的值类型或只读契约。相对路径、传递包含、对内部类型做前置声明均不得用于绕过限制。
- 每个普通模块公开 `include/milk/{module}/`，内部实现位于自身 `src/`。纯接口、生成目标、启动入口按各自职责设置可见性。
- `sources` 允许按目录或精确文件标明归属。最长匹配优先，用于分离共享目录的 MilkClientPlan 与 MilkPresentation、MilkTowerSetup 与 MilkTower。特殊公共头由 `publicHeaders` 显式列出。
- `librariesByTarget` 和 `librariesByInclude` 识别项目依赖包装名和三方头文件。`MilkCore.sections` 指定核心公开头所属子系统，内部实现按 src 下的目录归属。

## 如何复核实测图

[统一入口](development/build.md)的 `check` 子命令写出 `report.txt` 和 `report.json`，后者保留每条观测的文件、行号和来源。以当次 JSON 中的 `graphs` 为准，避免误读其他配置上次留下的图。

| 文件 | 来源和限制 |
| --- | --- |
| `target.mmd`、`core-target.mmd` | 由目标设计清单生成，表示允许关系 |
| `source.mmd`、`core-source.mmd` | 来自仓库自主源码的直接 include 和 CMake 声明。扫描覆盖平台条件分支，不包含第三方代码、协议生成物和测试替身 |
| `configured-<配置>.mmd` | 指定构建目录时读取 CMake File API 的 codemodel-v2。该图表示配置实际生成的构建顺序，可包含传递依赖，也可能省略纯接口目标。检查器按照目标清单的可达范围复核这些边。没有该证据时不生成此图 |

审查工具报告未识别的构建依赖、跨模块私有路径、未授权边、核心子系统越界和依赖环。CMake 源码扫描按字面声明提取，不能展开任意函数、变量或生成器表达式。值类型约束另列头文件引用供人工复核。目标构建成功、头文件独立编译、协议和通信语义仍需分别验证。
