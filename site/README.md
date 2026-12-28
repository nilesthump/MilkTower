# 奶塔试玩页

在仓库根目录执行 `bash site/build.sh`。需要 Bash、Node.js 20 或更新版本，以及支持 libwebp、libmp3lame 的 FFmpeg。输出目录为 `build/site/`。直接打开其中的 `index.html` 可离线浏览游戏介绍、特色牌与实机视频。Android 按钮直接下载公开的 APK，无需登录。Windows 试玩归档仍需登录 GitHub。

角色牌表直接读取 `content/tower.json`、各角色的卡牌文件和客户端的插图取样矩形。新增效果时需同步补齐网页描述，构建遇到无法描述的条件会失败。游戏内的曲目和图像仅在生成页面时转码。资源说明见[客户端素材](../assets/README.md)。

## 更新页面

网页源代码在 main。预览确认后，仅将 `build/site/` 内的静态文件发布至 gh-pages 根目录，保留 `.nojekyll`。gh-pages 只用于 Pages 部署。预览包继续由原有双端构建生成，站点更新不创建标签，不改变构建号。Windows 临时归档过期后，下载入口回到对应工作流。

`trailer.mp4` 使用 Linux Axmol 客户端实录，含奶蛙单人、五人选角、牌组详情、奶狗和奶鸡出牌、局域网双人、奶蛋与奶蛙首领战。联机段是同一台机器上的两个独立客户端经 TCP 通信。保留房主原声，片尾为标题画面。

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
