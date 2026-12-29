# 奶塔试玩页

在仓库根目录执行 `bash site/build.sh`。需要 Bash、Node.js 20 或更新版本，以及支持 libwebp、libmp3lame 的 FFmpeg。输出目录为 `build/site/`。直接打开其中的 `index.html` 可离线浏览游戏介绍、特色牌与实机视频。Android 按钮直接下载公开的 APK，无需登录。Windows 试玩归档仍需登录 GitHub。

角色牌表直接读取 `content/tower.json`、各角色的卡牌文件和客户端的插图取样矩形。新增效果时需同步补齐网页描述，构建遇到无法描述的条件会失败。游戏内的曲目和图像仅在生成页面时转码。资源说明见[客户端素材](../assets/README.md)。

## 牌面术语与校验

| 场景 | 对玩家的表述 | 规则边界 |
| --- | --- | --- |
| 出牌与返还 | 消耗 0 点能量、恢复 1 点能量、返还卡牌和消耗的能量 | 返还取决于目标失效策略和前置效果是否生效。「消耗」标签表示本场移出循环。 |
| 单体多段 | 连续 3 次对单体造成 4 点伤害 | 逐次判断防御、护盾和伤害。 |
| 群体与随机 | 对所有敌人各造成 6 点伤害、每次随机选择一个存活敌人 | 分开描述每段重选和同一随机目标。 |
| 伤害、击杀与恢复 | 本次攻击造成伤害后、自身恢复 1 点能量、每次出牌最多触发一次 | 多段或群攻共用一次判断。全体收益写明「全队存活角色各」。 |
| 吸血 | 自身恢复等同于本次攻击实际伤害总和的生命值 | 不超过缺失生命值。满血不触发「实际恢复生命值后」。有多次攻击时写清对应攻击。 |
| 时机 | 即时、结算 | 第一次攻击或显式延迟效果开始后，余下效果按顺序结算。 |

修改效果文案时，同时更新 [C++ 描述器](../modules/viewmodel/src/ScreenParts.cpp) 和 [网页转换器](catalog.mjs)。确认规则与文案一致后，在仓库根目录执行 `node site/catalog.mjs --update-sample > /dev/null`，逐行查看 [卡牌样本](card-sentences.txt) 的差异。`bash site/build.sh` 校验网页文本，`CardArt.AllShippedCardsMatchTheSiteByTimingAndSentence` 按牌号、时机和语句核对客户端详情。扩充客户端文字后还要复核 [字体子集](../assets/README.md)。

打开[图标预览](art/preview.html)可对照深浅背景、标题与各尺寸。主图标以游戏里的[奶蛙](../assets/art/heroes/frog.png)为参考生成，再转为 [96 × 96 像素矢量稿](art/Logo.svg)。[16 像素](art/Logo16.svg)和 [32 像素](art/Logo32.svg)版本单独调整眼睛、手掌与塔窗。安装 Inkscape、ImageMagick 7 和 Node.js 后运行 `bash site/art/export.sh`，得到游戏与官网共用的透明 PNG、Windows 与浏览器共用的 ICO、Android 矢量图标以及三张怪物图。怪物图像的脚底位置在 [外观配置](../assets/ui/client.json) 中按图片高度自顶向下的比例 `contactY` 标注，不包含飞行高度。

## 更新页面

网页源代码在 main。预览确认后，仅将 `build/site/` 内的静态文件发布至 gh-pages 根目录，保留 `.nojekyll`。gh-pages 只用于 Pages 部署。预览包继续由原有双端构建生成，站点更新不创建标签，不改变构建号。Windows 临时归档过期后，下载入口回到对应工作流。

`trailer.mp4` 为[三层远征开发版](https://github.com/nilesthump/MilkTower/commit/c81a6ebd3242d28aa5792180191661c24da176c0)的 50 秒实机剪辑。第 3 秒的主菜单镜头已按新图标重新录制。用 Linux Axmol 客户端离屏渲染，按固定种子回放点按、转牌和拖放，使用正式规则及素材。音效按战斗事件对齐，配乐取自游戏的普通战斗和首领战曲目。视频为 1280 × 720、30 fps、H.264 与 AAC。

| 起点 | 画面 |
| --- | --- |
| 00:00 | 灯笼菌和雷翼蛾遭遇战 |
| 00:03 | 主菜单、角色流派与湿地选路 |
| 00:09 | 转动手牌，拖动水弹攻击苔甲虫，击破雨盾 |
| 00:18 | 战后奖励、购买和穿戴晨星锤、查看晨曦羽翼 |
| 00:29 | 奶狗和奶鼠双人选角、选路与战斗。两进程在同一台机器上经 TCP 联机，录制房主画面 |
| 00:39 | 第三层王冠首领战和登顶结算 |

替换预告时，同步更新 `index.html` 的时长、章节起点及资源版本参数。播放与保存共用一个视频地址，`build.sh` 从片中提取封面。网页的实录与牌组展示跟随开发进度，公开 APK 和客户端升级清单单独维护。

## 发布 Android 试玩包

[v2026.12.0 构建 1701](https://github.com/nilesthump/MilkTower/releases/tag/v2026.12.0) 沿用原 Android arm64 调试签名包。发布前后均核对 APK 签名和 SHA-256，校验文件与 APK 一同提供。该预发布不改动客户端版本基线。

更新时将 `site/index.html` 中的 Android 按钮指向已发布 APK 的 `browser_download_url`，同步修改版本、构建号、大小及签名说明。下载地址使用公开附件的固定链接。用未登录的浏览器验证直链，下载后与该版本的 `SHA256SUMS.txt` 核对。禁用 JavaScript 或 Windows 临时归档过期时，Android 按钮仍应下载同一份 APK。

## 刷新 Windows 试玩包的下载入口

下载 Windows 和 Android 两个已通过的 Actions 归档，先用各自产物的 SHA-256 摘要核对 ZIP。以下命令的两个 ID 是归档的 artifact ID。过期时间取两份归档中较早的 `expires_at`，格式为 `YYYY-MM-DDTHH:MM:SSZ`。

```bash
python -B site/preview.py --windows "$WIN_ZIP" "$WIN_ID" --android "$APK_ZIP" "$APK_ID" --expires-at "$EXPIRES_AT"
bash site/build.sh
```

脚本检查两端来自同一提交、版本和构建号后，只写入 `site/preview.json`。两份归档信息用于追溯。构建时仅将 Windows 临时链接信息内嵌到 `catalog.js`，以支持离线打开网页。部署时不复制 `preview.json`。安装包、令牌和带签名的临时下载地址均不入库。

## 客户端版本清单

客户端读取 `version.json`，只比较版本和本平台的构建号。同版同号的重建不会提示更新。首次部署时，给上面的 Python 命令加 `--initial-version`，以已核对的两份试玩包建立 `site/version.json`。已有文件时拒绝覆盖。之后更新客户端版本清单只采用已验证的正式 GitHub Release，试玩包链接的变更不会触发升级。网页构建将 `site/version.json` 原样复制到站点根目录。

执行 `python -B -m unittest discover -s site` 验证归档匹配、首次版本保护、试玩包隔离和链接过期。测试只使用临时目录。

## 从正式 GitHub Release 生成版本清单

将已发布的稳定 Release 的 API 响应保存为 `release.json`，同时取得该版本的 `SHA256SUMS.txt`。在仓库根目录执行以下命令，可查看候选版本清单。

```bash
python -B site/release.py "$VERSION" release.json SHA256SUMS.txt
```

`VERSION` 应为完整标签，例如 `v2026.12.0`。沿用 [打包工具](../tools/build.py) 的文件名 `MilkTower-<版本>-bN-windows-release.zip` 和 `MilkTower-<版本>-bN-android-release.apk`。每个平台最多提供一个包，支持只发布一端。GitHub 附件标签应为 `完整文件名 · build N`，其中 N 是与文件名一致的正整数构建号。校验清单每行依次写 64 位小写 SHA-256、两个空格、完整文件名。

脚本核对标签、发布状态、构建号、附件上传状态、非空大小和 GitHub 返回的摘要。核对成功后仅输出 `version` 和已发布平台的 `builds`。复核后用输出更新 `site/version.json`，再构建并部署网页。脚本不发布版本，也不会自动改写站点文件。
