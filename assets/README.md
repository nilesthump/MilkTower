# 图形客户端资源

[Valley.png](art/Valley.png) 是为本项目生成的像素山谷，用于地图与结算。战斗使用以这张山谷为参考生成的 [Terrace.png](art/Terrace.png)，透视地砖和环形嵌线标出地面，缺图时回退到山谷。

[Atlas.png](art/Atlas.png) 是为本项目生成的透明精灵图集，包含蘑菇、蝙蝠、首领及八个图标。图集左上角的旧主角已停用。[场景代码](../modules/presentation/src/Scene.cpp)按原始像素矩形取样，替换图集时同步核对取样范围。

五张独立的透明 PNG 采用本项目确认的 AI 像素画。造型参考[奶氏家族图鉴](https://milkyfrog.com/company)，项目内没有打包网页原图。奶蛙采用[第二版全身图](art/heroes/frog.png)，其余为[奶蛋](art/heroes/egg.png)、[奶鼠](art/heroes/mouse.png)、[奶鸡](art/heroes/chicken.png)和[奶狗](art/heroes/dog.png)。本次用于非商业试玩，不提供第三方形象的授权声明。

角色表中的资源键对应 `art/heroes/<键>.png`，区分大小写。引擎等比缩放，水平翻转奶蛙和奶鼠使其朝向敌人。缺图时显示角色名。地图和结局沿用静态立绘。

战斗中由 [Puppet](../modules/presentation/src/Puppet.cpp) 在原始纹理上按部位取样。轮廓和关节以已转向的取样矩形为基准，左上角为原点，两轴都归一化到 0 至 300。更换立绘或图集时需复核关节、闭眼位置、动作极限处的接缝及图集邻接区域。[攻击粒子与弹体](../modules/presentation/src/CombatEffects.cpp)使用代码绘制。

`fonts/Tower.otf` 是 Noto Sans CJK SC Bold 的子集，使用 fontTools 从 NotoSansCJK-Bold.ttc 第 2 号字体（从 0 编号）提取并重命名。只含本次内置文字、基础拉丁字符及少量额外汉字。扩充文案时检查字形覆盖。

- [字体许可](licenses/NotoCJK.txt)
- [Axmol 许可](licenses/Axmol.txt) 与 [贡献者](licenses/AxmolAuthors.md)
- [nlohmann/json 许可](licenses/nlohmann-json.txt)
- [引擎其余依赖清单](https://github.com/axmolengine/axmol/blob/ffa7db8ef47ec1c256967849185c7441b903c0fa/3rdparty/README.md)
