# MilkTower

用 **Axmol + C++20** 开发的单机与局域网合作爬塔卡牌游戏。可以选奶蛙、奶蛋、奶鼠、奶鸡或奶狗挑战四层星露之塔，途中选路、战斗、休息和扩充牌组。支持两台设备组队。

![奶蛙在露台上迎战前排蘑菇和后排蝙蝠，手牌沿底部转盘排列](docs/screenshots/Battle.png)

[查看选角与路线](docs/screenshots/Map.png) · [客户端设计](docs/architecture/client.md) · [测试记录](docs/evidence.md)

## 现在就玩

登录 GitHub，选择下方对应平台最近一次通过的主分支构建，在页面底部下载临时产物。构建保留 14 天。

| 平台 | 运行 |
| --- | --- |
| [Windows x64](https://github.com/nilesthump/MilkTower/actions/workflows/client.yml) | 解压 `MilkTower-Windows-x64`，保留资源目录，双击 `MilkTower.exe`。需要 x64 版本的 Microsoft Visual C++ 运行库 |
| [Android arm64](https://github.com/nilesthump/MilkTower/actions/workflows/android.yml) | 解压 `MilkTower-Android-arm64`，安装其中的调试 APK，横屏游玩。最低 Android 8.0 |
| [Windows 文字战斗](https://github.com/nilesthump/MilkTower/actions/workflows/headless.yml) | 解压 `MilkTower-Windows-Console`，双击 `Play.cmd`。仅用于单场规则实验 |

在首层地图底部点选角色，默认选中奶蛙。点击金框地点就会锁定本局角色。单机每局一名角色，五人共用起始牌组和战斗规则。重新开始时保留上次选择，进场前可改选。

左右拖动底部转盘，或点两侧箭头循环查看手牌，桌面端也能用滚轮和左右方向键。转盘同时显示最多五张牌，点任意一张会转到中央并抬起。单体牌点金框中的敌人，其他牌点「打出卡牌」。点空白或按 Esc 取消。顶部可检查本局牌组、抽牌堆、弃牌堆和已消耗的牌。

五名角色与蘑菇、蝙蝠、首领都有待机、攻击、受击和死亡动作。多段攻击逐次显示伤害，同批群攻同时命中。播放中点右下角「跳过」、按 Esc 或鼠标右键，可以直接查看结算结果。

每回合抽五张。主动结束可撤销，确认后敌方行动。击败普通敌人后可以三选一或跳过奖励。营地只回复生命，首领战决定最终胜败。当前进度只在内存中保存，退出应用会丢失本局。

[卡牌声明](docs/contracts/content.md) · [爬塔地图](content/tower.json) · [战斗入口](modules/core/include/milk/core/Battle.hpp) · [构建与测试](docs/development/build.md) · [实测范围](docs/evidence.md)

[文档导航](docs/index.md) · [架构审查](docs/review.md) · [模型图册](docs/models/README.md) · [决策索引](docs/adr/README.md) · [参与开发](CONTRIBUTING.md)

## 双人局域网

两台设备运行同一构建和规则目录，连入允许设备互访的可信局域网。首层点「局域网」，各自选角。一人创建房间，另一人搜索房间或手输房主 IPv4 地址，默认端口 37621，UDP 用于发现，TCP 用于对局。客人准备后由房主开始。离线单机不会监听端口。

现阶段房主选路，两人各自出牌、选奖励。跳过一轮仍可继续行动，主动结束可以撤销。双方确认才开始敌方行动。连接中断时返回单机，当前版本还不能断点续玩。

## 一次出牌如何到达所有设备

以一张先抽牌、再攻击的卡为例。房主立即结算抽牌，等所有角色完成选择后再按规则执行攻击。如果目标在这期间死亡，抽牌仍然有效，卡牌和费用不退。单机也执行同一套规则，只有一个角色时无需等待网络或额外确认。

![本地操作和局域网命令共同进入权威会话，结算后分别驱动画面、同步和保存](docs/models/rendered/overview.svg)

[查看这张图的源文件](docs/models/overview.mmd) · [完整时序](docs/models/rendered/play.svg)

## 从哪个问题开始读

| 设计问题 | 对应文档 |
| --- | --- |
| 为什么规则可以脱离 Axmol 独立运行？ | [总体架构](docs/architecture.md) · [模块与接口](docs/components.md) |
| 五次两点和一次十点如何分别计算？ | [战斗结算](docs/architecture/battle.md) · [声明式内容](docs/contracts/content.md) |
| 选路、商店、剧情和随机数如何避免重抽？ | [爬塔流程](docs/architecture/adventure.md) |
| 两个人能否接管五个角色？房主掉线怎么办？ | [局域网会话](docs/architecture/lan.md) · [协议](docs/contracts/protocol.md) · [存档恢复](docs/architecture/recovery.md) |
| 动画播放到一半能否继续操作？ | [表现层](docs/architecture/client.md) |
| 如何治理主分支、编码、构建与测试？ | [仓库约定](AGENTS.md) · [开发与验证](docs/development/build.md) |

目标架构以 **Axmol + C++20** 为基础。战斗流程在编译期声明，卡牌效果、地图和剧情通过受约束的数据定义。联机采用 Asio、TCP 和 UDP，通信与存档分别使用独立的 Protobuf 定义，SQLite 管理各设备的存档副本。
