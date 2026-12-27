# 最新验证摘要

本次范围包括五层远征、独立战位、房主增量同步、分支存档、客户端交互和工程检查。按编号查看[玩法与会话 001–046](adr/coverage-game.md)和[客户端与工程 047–085](adr/coverage-engineering.md)。仓库中的决策、代码实现和设备验收分别记录。

## 已执行

| 环境 | 结果 | 观察内容 |
| --- | --- | --- |
| Linux x86-64 Debug / Release | 各 191 项通过 | 含核心、卡牌目录、地图、角色、存档、联机、投影、声明和跨平台向量。独立编译公开头 |
| Linux ASan + UBSan | 191 项通过 | 随机回放、拒绝无副作用、故障注入。关闭 LeakSanitizer，未据此判断长期泄漏 |
| Android arm64 NDK，QEMU 用户态 | 四组向量通过 | 与 Linux 使用同一份[固定向量](../tests/portable/Vectors.cpp)，核对洗牌、字段字节、待结算恢复和 256 组战斗 |
| 双客户端实测 | 30 秒、900 帧 | Linux Axmol 两个进程、两份 SQLite，自动搜房、准备、投票、群攻加盾、连击回费、共同确认及敌方行动，进入下一回合 |
| 客户端交互 | 40 次往返、241 次点击 | Xvfb 上检查暂停、牌堆、详情和逐层返回。战斗往返期间常驻内存起止均为 171352 KiB，峰值 171372 KiB |
| 仓库检查 | 85 条决策、16 对模型和预览、14 个生产目标 | 引用、锚点、格式、实际依赖、三个工作流语法与[结构审查](development/structure-review.md)。工具回归 14 项通过 |

## 关键失败路径

- [真实回环](../tests/lan/CoopTest.cpp)覆盖旧四层登顶、正式地图同屏五席、房主分发声明包、双方独立读档。访客用副本新建房间，原房主加入后继续上一笔待结算攻击。模拟访客首次写入节点失败，双端保持阻塞，重试后只发放一次奖励。
- [可控传输](../tests/lan/RecoveryTest.cpp)在正式编解码器外丢弃、损坏或重复消息。检查整批校正、重复提交、旧控制代次、共享余额冲突、五秒边界撤销、重连凭据、超时、断线保存退出、必需图像补齐和连续触摸。
- [领域迁移](../tests/application/ArchiveTest.cpp)和[存储迁移](../tests/storage/StoreTest.cpp)使用受控的旧结构夹具，校验源记录不变、游标连续、未知结构拒绝及独立分支。没有来自历史正式发行版的用户存档。
- [测试设计](development/testing.md)及[构建说明](development/build.md)提供复核入口。早期单人对局截图示例见[地图](screenshots/Map.png)和[战斗](screenshots/Battle.png)。

## 验证边界

同机两个客户端走实际网络栈。尚未在 Windows 电脑和 Android 实机间通过同一路由器联调，也未实测手机休眠、触摸和低内存回收。远端结果以本提交的 [Headless](https://github.com/nilesthump/MilkTower/actions/workflows/headless.yml)、[Client](https://github.com/nilesthump/MilkTower/actions/workflows/client.yml) 和 [Android](https://github.com/nilesthump/MilkTower/actions/workflows/android.yml) 作业为准。开发构建和附件独立于正式发布，未创建版本标签。
