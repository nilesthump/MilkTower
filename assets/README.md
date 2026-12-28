# 图形客户端资源

[Valley.png](art/Valley.png) 是为本项目生成的像素山谷，用于地图与结算。战斗使用以这张山谷为参考生成的 [Terrace.png](art/Terrace.png)，透视地砖和环形嵌线标出地面，缺图时回退到山谷。

[Atlas.png](art/Atlas.png) 是为本项目生成的透明精灵图集，包含蘑菇、蝙蝠、首领及八个图标。图集左上角的旧主角已停用。[图形适配器](../modules/presentation/src/Visuals.cpp)按[外观清单](ui/client.json)的原始像素矩形取样，替换图集时同步核对取样范围。

五张独立的透明 PNG 采用本项目确认的 AI 像素画。造型参考[奶氏家族图鉴](https://milkyfrog.com/company)，项目内没有打包网页原图。奶蛙采用[第二版全身图](art/heroes/frog.png)，其余为[奶蛋](art/heroes/egg.png)、[奶鼠](art/heroes/mouse.png)、[奶鸡](art/heroes/chicken.png)和[奶狗](art/heroes/dog.png)。本次用于非商业试玩，不提供第三方形象的授权声明。

[外观清单](ui/client.json)独立于战斗规则。客户端按 `desktop` 或 `android` 读取安全区边距、滑动阈值和纹理预算。`pictures` 下用稳定的资源键绑定文件、作用域、可选取样矩形与水平翻转。`captions` 可替换完整显示字符串，`font` 使用本地 OTF 字体。变更图集或布局后需重新启动客户端。

`playback` 的时间参数单位为秒，`fast` 是播放倍率。`controls` 只接受已注册的 `speed` 和 `skip` 操作，保留中央区域给手牌。受击、倒下以及命中对象均由已提交的战斗事件决定。图形客户端默认启用音频，可用 `-DMILK_PLAY_AUDIO=OFF` 构建静音版本。[音乐与音效](audio/)由本项目使用 Sound 生成并剪辑、调平。三首原创器乐循环分别对应探索、普通战斗和首领战。十个 WAV 用于入队、发牌、选牌、出手、施法、命中、格挡、倒下、胜利和失败。可在外观清单的 `audio` 中更换文件。

[基础卡画](art/CoreCards.png)和[角色卡画](art/HeroCards.png)是为本项目生成的两张 AI 像素插画图集，分别按 3×3 和 5×5 编排。规则只引用卡牌编号，取样矩形见外观清单。

角色表中的资源键对应 `art/heroes/<键>.png`，区分大小写。引擎等比缩放，水平翻转奶蛙和奶鼠使其朝向敌人。缺图时显示角色名。地图和结局沿用静态立绘。

战斗中由 [Puppet](../modules/presentation/src/Puppet.cpp) 在原始纹理上按部位取样。轮廓和关节以已转向的取样矩形为基准，左上角为原点，两轴都归一化到 0 至 300。更换立绘或图集时需复核关节、闭眼位置、动作极限处的接缝及图集邻接区域。[攻击粒子与弹体](../modules/presentation/src/CombatEffects.cpp)使用代码绘制。

`fonts/Tower.otf` 是 Noto Sans CJK SC Bold 的子集，使用 fontTools 从 NotoSansCJK-Bold.ttc 第 2 号字体（从 0 编号）提取并重命名。只含本次内置文字、基础拉丁字符及少量额外汉字。扩充文案时检查字形覆盖。

- [OpenAL Soft 许可](licenses/OpenAL-Soft.txt)、[BSD 声明](licenses/OpenAL-BSD.txt)与[随引擎使用的源代码](https://github.com/axmolengine/axmol/tree/ffa7db8ef47ec1c256967849185c7441b903c0fa/3rdparty/openal)
- [字体许可](licenses/NotoCJK.txt)
- [Axmol 许可](licenses/Axmol.txt) 与 [贡献者](licenses/AxmolAuthors.md)
- [nlohmann/json 许可](licenses/nlohmann-json.txt)
- [引擎其余依赖清单](https://github.com/axmolengine/axmol/blob/ffa7db8ef47ec1c256967849185c7441b903c0fa/3rdparty/README.md)
