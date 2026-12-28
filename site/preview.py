"""核对两份已验证的 Actions 归档，刷新网页的临时下载入口。"""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import sys
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build import check_version

ARCHIVES = {
    "windows": ("milk-build.json", "MilkTower.exe", "release"),
    "android": ("MilkTower-Android-build.json", "MilkTower-Android-arm64-debug.apk", "debug"),
}


def inspect(platform, path, artifact_id):
    metadata, binary, config = ARCHIVES[platform]
    with ZipFile(path) as package:
        report = json.loads(package.read(metadata))
        if package.getinfo(binary).file_size == 0:
            raise ValueError(f"{path} 的 {binary} 为空")
    if (report["platform"] != platform or report["config"] != config
            or report["channel"] != "ci" or report["succeeded"] is not True
            or report["configureOnly"] is not False):
        raise ValueError(f"{path} 不是已成功打包的 {platform} {config} 构建")
    if not all(re.fullmatch(r"[1-9][0-9]*", value) for value in (report["runId"], artifact_id)):
        raise ValueError("Actions 运行和产物 ID 必须是正整数")
    version, number = report["version"], report["buildNumber"]
    if type(number) is not int or not re.fullmatch(r"[0-9a-f]{40}", report["revision"]):
        raise ValueError(f"{path} 的构建号或提交号无效")
    check_version(version, number)
    if int(version.rsplit(".", 1)[1]) > 65535:
        raise ValueError("客户端支持的修订号上限是 65535")
    return (version, number, report["revision"]), {"run": report["runId"], "artifact": artifact_id}


def manifest(windows, android, expires_at):
    expiry = datetime.strptime(expires_at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc)
    if expiry <= datetime.now(timezone.utc):
        raise ValueError("请使用尚未过期的 Actions 归档")
    identity, win = inspect("windows", *windows)
    other, apk = inspect("android", *android)
    if identity != other or win["artifact"] == apk["artifact"]:
        raise ValueError("两端必须来自同一提交、版本与构建号，且产物 ID 不同")
    version, number, revision = identity
    return {
        "schemaVersion": 1,
        "version": version,
        "buildNumber": number,
        "revision": revision,
        "downloads": {"expiresAt": expires_at, "windows": win, "android": apk},
    }


def save(directory, data, initial_version=False):
    if initial_version:
        number = data["buildNumber"]
        baseline = {"version": data["version"], "builds": {"windows": number, "android": number}}
        # Exclusive creation prevents a preview refresh from replacing a published version.
        with (directory / "version.json").open("x", encoding="utf-8") as target:
            target.write(json.dumps(baseline, indent=2) + "\n")
    output = directory / "preview.json"
    output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for platform in ARCHIVES:
        parser.add_argument("--" + platform, nargs=2, metavar=("ZIP", "ARTIFACT_ID"), required=True)
    parser.add_argument("--expires-at", required=True, help="两份归档较早的 UTC 过期时间")
    parser.add_argument("--initial-version", action="store_true", help="仅首次建立客户端版本基线，拒绝覆盖")
    args = parser.parse_args()
    try:
        data = manifest(args.windows, args.android, args.expires_at)
        print(save(ROOT / "site", data, args.initial_version))
    except (BadZipFile, OSError, KeyError, TypeError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
