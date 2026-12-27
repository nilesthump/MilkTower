# 图形客户端资源

[Valley.png](art/Valley.png) 和 [Atlas.png](art/Atlas.png) 是为本项目生成的原创像素风场景与透明精灵图集。前者用于地图、战斗与结算，后者包含奶蛙、蘑菇、蝙蝠、首领及八个图标。[场景代码](../modules/presentation/src/Scene.cpp)按原始像素矩形取样，替换图集时同步核对取样范围。首版没有角色逐帧动画。

`fonts/Tower.otf` 是 Noto Sans CJK SC Bold 的子集，使用 fontTools 从 NotoSansCJK-Bold.ttc 第 2 号字体（从 0 编号）提取并重命名。只含本次内置文字、基础拉丁字符及少量额外汉字。扩充文案时检查字形覆盖。

- [字体许可](licenses/NotoCJK.txt)
- [Axmol 许可](licenses/Axmol.txt) 与 [贡献者](licenses/AxmolAuthors.md)
- [nlohmann/json 许可](licenses/nlohmann-json.txt)
- [引擎其余依赖清单](https://github.com/axmolengine/axmol/blob/ffa7db8ef47ec1c256967849185c7441b903c0fa/3rdparty/README.md)
