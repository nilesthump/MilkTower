# MilkTower

用 **Axmol + C++20** 开发的单机与局域网合作爬塔卡牌游戏。奶蛙、奶蛋、奶鼠、奶鸡和奶狗可以单独出战，也可以组队挑战三层星露之塔，每层经过五个地点。途中有战斗、营地、商店、分支剧情和首领。

![奶蛙在露台上迎战前排蘑菇和后排蝙蝠，手牌沿底部转盘排列](docs/screenshots/Battle.png)

[查看选角与路线](docs/screenshots/Map.png) · [客户端设计](docs/architecture/client.md) · [测试记录](docs/evidence.md)

## 现在就玩

登录 GitHub，选择下方对应平台最近一次通过的主分支构建，在页面底部下载临时产物。构建保留 14 天。

| 平台 | 运行 |
| --- | --- |
| [Windows x64](https://github.com/nilesthump/MilkTower/actions/workflows/client.yml) | 解压 `MilkTower-Windows-x64`，保留资源目录，双击 `MilkTower.exe`。需要 x64 版本的 Microsoft Visual C++ 运行库 |
| [Android arm64](https://github.com/nilesthump/MilkTower/actions/workflows/android.yml) | 解压 `MilkTower-Android-arm64`，安装其中的调试 APK，横屏游玩。最低 Android 8.0 |
| [Windows 文字战斗](https://github.com/nilesthump/MilkTower/actions/workflows/headless.yml) | 解压 `MilkTower-Windows-Console`，双击 `Play.cmd`。仅用于单场规则实验 |

**检查更新**　在地图或战斗中打开「设置」，点击「检查更新」。仅此时读取[官网版本清单](https://nilesthump.github.io/MilkTower/version.json)，按当前平台判断是否有新版本或同版本新构建。同版同号不提示。选择「前往下载」会用浏览器打开 GitHub 对应版本的发布页，选择「稍后再说」可返回设置。游戏不会自动下载或安装。

从主菜单选择单人游戏或局域网联机。设置角色数量后，在自己的战位选择角色，预览流派、牌组、奖励候选和金币加成。单机可控制一至五名角色。进入地图后，使用文字按钮切换受控角色。生命、牌组、能量、装备和宝物各自独立。每名玩家拥有自己的钱包。

五套牌的侧重点依次为奶蛙连击回能、奶蛋护盾转攻、奶鼠抽牌追击、奶鸡群攻收割、奶狗护队吸血。每套以 25 张牌开局，首次抽 5 张，共有 34 张不同的牌。地图、战斗、首领各有一首循环配乐，在设置中可以分别调节音乐和音效。

左右拖动底部转盘，或点两侧箭头循环查看手牌，桌面端也能用滚轮和左右方向键。转盘同时显示最多五张牌，点任意一张会转到中央并抬起。单体牌点金框中的敌人，其他牌点「打出卡牌」。也可向上拖牌，在合法区域或指定敌人上松手。点空白或按 Esc 取消。顶部可检查本局牌组、抽牌堆、弃牌堆和已消耗的牌。

五名角色与蘑菇、蝙蝠、首领都有待机、攻击、受击和死亡动作。多段攻击逐次显示伤害，同批群攻同时命中。播放中点右下角「跳过」、按 Esc 或鼠标右键，可以直接查看结算结果。

主动结束后有五秒撤销时间，全部确认可以提前结束。全队耗尽可用行动时直接推进，先结算攻击可能带来的能量回复。普通战斗胜利后各角色三选一或跳过，统一发奖。商店允许刷新，剧情可先投票再独立选择。

雨天的营地额外恢复生命，地面怪物开场获得护盾。普通战斗和中途首领胜利分别获得 5 金和 10 金。可在地图上穿戴武器、查看宝物或花 12 金移除一张牌。详见[地图和怪物](docs/campaign.md)与[经济系统](docs/economy.md)。

每台设备都保存进度。在主菜单点击「继续上次远征」会建立独立分支。战斗进行中可以恢复上次已存盘的选择轮次。使用暂停菜单可从已有多人进度重新开房。

[卡牌声明](docs/contracts/content.md) · [爬塔地图](content/tower.json) · [战斗入口](modules/core/include/milk/core/Battle.hpp) · [构建与测试](docs/development/build.md) · [实测范围](docs/evidence.md)

[文档导航](docs/index.md) · [架构审查](docs/review.md) · [模型图册](docs/models/README.md) · [决策索引](docs/adr/README.md) · [参与开发](CONTRIBUTING.md)

## 双人局域网

两台设备连接同一个允许设备互访的可信局域网。房主点「局域网联机」，设置二至五个战位后创建房间。队友点「加入游戏」，选择房间、接受邀请或手输房主 IPv4 地址。默认端口 37621，UDP 负责发现，TCP 负责对局。规则包缺失时可由房主补齐。确认战位和选角后，客机准备，由房主开始。离线单机不会监听端口。

选路默认按参与者表决，平票采用房主选择。可以转让角色控制权、赠送金币。断线时暂停，原房主可等待重连，每次等待 30 秒。也可以接管、另开房间或保存退出。无需原房主在线即可从本机存档继续。

## 一次出牌如何到达所有设备

以一张先抽牌、再攻击的卡为例。房主立即结算抽牌，等所有角色完成选择后再按规则执行攻击。如果目标在这期间死亡，抽牌仍然有效，卡牌和能量不退。单机也执行同一套规则，只有一个角色时无需等待网络或额外确认。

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
