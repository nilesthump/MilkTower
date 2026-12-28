# 最新验证摘要

本次范围包括五层远征、独立战位、房主增量同步、分支存档、客户端交互和工程检查。按编号查看[玩法与会话 001–046](adr/coverage-game.md)和[客户端与工程 047–085](adr/coverage-engineering.md)。仓库中的决策、代码实现和设备验收分别记录。

## 客户端更新检测

[检查用例](../tests/UpdateTests.cpp)覆盖日历版本、同号重建、无效清单、手动检查、平台匹配、离开取消、离线重试和无版本的本地构建。平台读取层已用 Linux 连接、MinGW 编译和 Java 模拟连接分别检查。Windows 与 Android 设备上的启动、系统浏览器跳转和安装仍需实测。

## 牌组与声音预览基线

Linux Debug、Release 各 210 项测试全部通过，公开头独立编译通过。构建工具 16 项测试通过。

- [角色牌组](../tests/application/LoadoutTest.cpp)覆盖五名角色的牌组、奖励与存档恢复，[两条路线](../tests/application/RunTest.cpp)用五套牌逐一通关。[卡面](../tests/viewmodel/CardArtTest.cpp)覆盖插图映射与详情。
- Linux Axmol 客户端经 PulseAudio 录制双声道。在音乐静音时回采匹配发牌、选牌、出手和受击音效。两项均静音后战斗继续，恢复音乐后再次输出。五名角色、详情与转盘在 Xvfb 上实机检查。另录制双客户端投票、共同出牌和首领战。修复存档完成通知打断终局动画后，逐帧确认首领倒下先于登顶页面出现。Windows 和 Android 真机听测仍待完成。

## 上一版基线

| 环境 | 结果 | 观察内容 |
| --- | --- | --- |
| Linux x86-64 Debug / Release | 各 199 项通过 | 含核心、卡牌目录、地图、角色、存档、联机、投影、声明和跨平台向量。独立编译公开头 |
| Linux ASan + UBSan | 199 项通过 | 随机回放、拒绝无副作用、故障注入。关闭 LeakSanitizer，未据此判断长期泄漏 |
| Android arm64 NDK，QEMU 用户态 | 四组向量通过 | 与 Linux 使用同一份[固定向量](../tests/portable/Vectors.cpp)，核对洗牌、字段字节、待结算恢复和 256 组战斗 |
| 双客户端实测 | 30 秒、900 帧 | Linux Axmol 两个进程、两份 SQLite，自动搜房、准备、投票、群攻加盾、连击回费、共同确认及敌方行动，进入下一回合 |
| 访客资源兼容 | 四份检查点逐字节相同 | 移除访客端奶鼠贴图，将本地初始生命从 40 改为 39。双进程连接后补齐兼容图并使用房主规则，两个数据库的版本 1、3、5、9 内容一致 |
| 客户端交互 | 40 次往返、241 次点击 | Xvfb 上检查暂停、牌堆、详情和逐层返回。战斗往返期间常驻内存起止均为 171352 KiB，峰值 171372 KiB |
| 仓库检查 | 85 条决策、16 对模型和预览、14 个生产目标 | 引用、锚点、格式、实际依赖、三个工作流语法与[结构审查](development/structure-review.md)。工具回归 15 项通过 |

## 五层双人验收

[正式牌组远征](../tests/lan/ExpeditionTest.cpp)在首层进入风铃哨站，刷新商店，投票进入星露回声，两名角色分别选择捡起星露与离开，经过第四层后击败首领。每层结束后从两个独立数据库重新读取节点快照，核对路径、规则包、领域摘要、反序列化和载荷字节。断言覆盖双方胜利。固定种子下使用不同选牌策略还实测了两次独立通关，保留原始牌组与敌人参数。

## 关键失败路径

- [超预算续算](../tests/application/RunTest.cpp)用 64 段命中与每次 64 条自疗反应复现初始预算耗尽。续算结果与手动分段控制组的完整状态和事件逐项相同。加倍攻击使第二次仍超限，保留首次护盾和最终诊断，未提交伤害与反应次数。[异常游标](../tests/core/TransactionTest.cpp)拒绝已抽牌却标为未生效的待结算动作。
- [广播时断线](../tests/lan/RecoveryTest.cpp)覆盖房主提交出牌后发送失败。修复前保存退出丢失该次出牌，两条路径均将来源版本写为 2。修复后保存退出、接管均保留待结算动作与版本 3，该测试在消毒器构建连续通过 12 次。
- [多角色结束](../tests/viewmodel/NavigationTest.cpp)复现敌人生命由 12 变为 6 但连击动画为空。现在本次操作保留两拍，下次自动超时只播放敌方行动。
- [真实回环](../tests/lan/CoopTest.cpp)覆盖旧四层登顶、正式地图同屏五席、房主分发声明包、双方独立读档。访客用副本新建房间，原房主加入后继续上一笔待结算攻击。模拟访客首次写入节点失败，双端保持阻塞，重试后只发放一次奖励。
- [可控传输](../tests/lan/RecoveryTest.cpp)在正式编解码器外丢弃、损坏或重复消息。检查整批校正、重复提交、旧控制代次、共享余额冲突、五秒边界撤销、重连凭据、超时、断线保存退出、必需图像补齐和连续触摸。
- [领域迁移](../tests/application/ArchiveTest.cpp)和[存储迁移](../tests/storage/StoreTest.cpp)使用受控的旧结构夹具，校验源记录不变、游标连续、未知结构拒绝及独立分支。没有来自历史正式发行版的用户存档。
- [测试设计](development/testing.md)及[构建说明](development/build.md)提供复核入口。早期单人对局截图示例见[地图](screenshots/Map.png)和[战斗](screenshots/Battle.png)。

[Windows 初次回归](https://github.com/nilesthump/MilkTower/actions/runs/52161689160)的排队测试在测试连接提交时遇到 SQLITE_BUSY。改用独占锁控制排队时机，在 Linux 连续执行 60 次通过。另用独立事务验证真实等待超时、失败无提交、释放后原版重试。生产数据库的超时和事务策略保持不变。[修复提交的复验](https://github.com/nilesthump/MilkTower/actions/runs/52162638255)中，Windows 与 Linux 的 Debug 和 Release 均通过当时的 193 项回归。

## 验证边界

同机两个客户端走实际网络栈。尚未在 Windows 电脑和 Android 实机间通过同一路由器联调，也未实测手机休眠、触摸和低内存回收。远端结果以本提交的 [Headless](https://github.com/nilesthump/MilkTower/actions/workflows/headless.yml)、[Client](https://github.com/nilesthump/MilkTower/actions/workflows/client.yml) 和 [Android](https://github.com/nilesthump/MilkTower/actions/workflows/android.yml) 作业为准。开发构建和附件独立于正式发布，未创建版本标签。
