"""用稳定版的已上传附件和校验清单生成客户端版本信息，仅输出到标准输出。"""

import argparse
import json
from pathlib import Path
import re


def manifest(version, release, checksums):
    match = re.fullmatch(r"v[1-9][0-9]{3}\.(?:0[1-9]|1[0-2])\.(0|[1-9][0-9]{0,4})", version)
    if not match or int(match[1]) > 65535 or release.get("tag_name") != version:
        raise ValueError("版本无效或与 GitHub Release 标签不符")
    if release.get("draft") is not False or release.get("prerelease") is not False:
        raise ValueError("只允许已发布的稳定版本")

    sums = {}
    for line in checksums.splitlines():
        entry = re.fullmatch(r"([0-9a-f]{64})  (.+)", line)
        if not entry or entry[2] in sums:
            raise ValueError("SHA256SUMS.txt 中有无效或重复条目")
        sums[entry[2]] = "sha256:" + entry[1]

    files = {}
    for asset in release["assets"]:
        name = asset["name"]
        if name in files:
            raise ValueError(f"重名附件 {name}")
        files[name] = asset

    # 只接受 tools/build.py 的正式包。两端可独立发布，但任意一端有残缺记录就拒绝生成。
    builds = {}
    for name in sorted(files.keys() | sums.keys()):
        package = re.fullmatch(r"MilkTower-(.+)-b([^-]+)-(windows-release\.zip|android-release\.apk)",
                               name)
        if not package:
            continue
        platform = package[3].split("-")[0]
        if not re.fullmatch(r"[1-9][0-9]{0,9}", package[2]):
            raise ValueError(f"无效的构建号 {name}")
        number = int(package[2])
        if package[1] != version or number > 2147483647 or platform in builds:
            raise ValueError(f"版本、构建号或平台冲突 {name}")
        asset = files.get(name, {})
        size = asset.get("size")
        if (asset.get("state") != "uploaded" or type(size) is not int or size < 1
                or name not in sums or asset.get("digest") != sums[name]
                or asset.get("label") != f"{name} · build {number}"):
            raise ValueError(f"缺少或无法验证附件 {name}")
        builds[platform] = number
    if not builds:
        raise ValueError("未找到正式的 Windows ZIP 或 Android APK")
    return {"version": version, "builds": builds}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    parser.add_argument("release", type=Path)
    parser.add_argument("checksums", type=Path)
    args = parser.parse_args()
    try:
        data = manifest(args.version, json.loads(args.release.read_text("utf-8")),
                        args.checksums.read_text("utf-8"))
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        parser.error(str(error))
    print(json.dumps(data, indent=2))
