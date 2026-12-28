"""双端构建和离线验证入口。仅在本地生成产物，不签名、打标签或发布。"""

from datetime import datetime, timedelta, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZipFile

AXMOL_COMMIT = "ffa7db8ef47ec1c256967849185c7441b903c0fa"
VERSION = re.compile(r"v[1-9]\d{3}\.(?:0[1-9]|1[0-2])\.(?:0|[1-9]\d*)", re.ASCII)


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], encoding="utf-8").strip()


def check_version(version, number):
    if version is None and number is None:
        return
    if not version or not VERSION.fullmatch(version) or not number or not 1 <= number <= 2100000000:
        raise ValueError("同时指定 --version vYYYY.MM.PATCH 和范围为 1..2100000000 的 --number")


def next_version(tags, month):
    if not VERSION.fullmatch(f"v{month}.0"):
        raise ValueError("月份应为 YYYY.MM")
    base = f"v{month}."
    patches = [int(tag[len(base):]) for tag in tags if tag.startswith(base) and VERSION.fullmatch(tag)]
    return base + str(max(patches, default=-1) + 1)


def preview_version(root, attempt):
    """同一主线提交的各平台共享开发编号。首次尝试和任务重试可区分。"""
    if git(root, "rev-parse", "--is-shallow-repository") != "false":
        raise ValueError("CI 编号需要完整 Git 历史")
    if not 1 <= attempt <= 99:
        raise ValueError("CI 尝试次数应在 1 到 99 之间")
    # 仅本次主线开发包允许按提交尾注原号重建，下一次提交自动恢复常规计数。
    if os.environ.get("GITHUB_REF") == "refs/heads/main" and os.environ.get("GITHUB_EVENT_NAME") == "push":
        override = git(root, "log", "-1", "--format=%(trailers:key=Rebuild-Preview,valueonly)")
        if override:
            version, number = override.split("+")
            check_version(version, int(number))
            return version, int(number)
    timestamp = int(git(root, "show", "-s", "--format=%ct", "HEAD"))
    month = datetime.fromtimestamp(timestamp, timezone(timedelta(hours=8))).strftime("%Y.%m")
    tags = git(root, "tag", "--list", f"v{month}.*", "--merged", "HEAD").splitlines()
    count = int(git(root, "rev-list", "--first-parent", "--count", "HEAD"))
    return next_version(tags, month), count * 100 + attempt


def build_commands(root, args, directory, engine):
    check_version(args.version, args.number)
    if args.jobs < 1:
        raise ValueError("并行数至少为 1")
    if args.package and (not args.version or args.configure_only):
        raise ValueError("生成归档需要版本号、构建号和完整构建")
    config = args.config.capitalize()
    jobs = str(args.jobs)
    if args.platform == "android":
        if args.define or args.build_dir:
            raise ValueError("Android 由 Gradle 管理构建目录和 CMake 参数")
        wrapper = engine / "templates/common/proj.android" / ("gradlew.bat" if os.name == "nt" else "gradlew")
        command = [str(wrapper), "-p", "platform/android", "--no-daemon", f"--max-workers={jobs}"]
        if args.version:
            command.extend([f"-PmilkVersion={args.version}", f"-PmilkBuildNumber={args.number}"])
        command.append(":app:tasks" if args.configure_only else f":app:assemble{config}")
        return [(root, command)]

    windows = args.platform == "windows"
    cwd = root / "apps/game" if windows else root
    preset = "windows" if windows else args.config
    configure = ["cmake", "--preset", preset, "-B", str(directory)]
    if windows:
        configure.append(f"-DAX_ROOT={engine}")
        if args.version:
            configure.extend([f"-DMILK_APP_VERSION={args.version}", f"-DMILK_BUILD_NUMBER={args.number}"])
        else:
            configure.extend(["-UMILK_APP_VERSION", "-UMILK_BUILD_NUMBER"])
    configure.extend("-D" + arg for arg in args.define)
    steps = [(cwd, configure)]
    if args.configure_only:
        return steps
    build = ["cmake", "--build", str(directory), "--config", config, "--parallel", jobs]
    if windows:
        steps.append((cwd, build + ["--target", "MilkTower"]))
    else:
        steps.extend([
            (cwd, build),
            (cwd, build + ["--target", "all_verify_interface_header_sets"]),
            (cwd, ["ctest", "--test-dir", str(directory), "-C", config, "--output-on-failure",
                   "--no-tests=error"]),
        ])
    return steps


def archive(root, args, directory, output, revision):
    """打包成功后再发布本地清单。桌面使用实际着色器目录，避免把目录链接写入归档。"""
    label = f"MilkTower-{args.version}-b{args.number}-{args.platform}-{args.config}"
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as tmp:
        work = Path(tmp)
        stage = work / "stage"
        package = work / "package"
        package.mkdir()
        config = args.config.capitalize()
        if args.platform == "android":
            variant = root / "platform/android/app/build/outputs/apk" / args.config
            metadata = json.loads((variant / "output-metadata.json").read_text("utf-8"))
            element, = metadata["elements"]
            if (element["versionName"], element["versionCode"]) != (args.version, args.number):
                raise ValueError("APK 版本与构建参数不符")
            artifact = package / (label + ".apk")
            shutil.copyfile(variant / element["outputFile"], artifact)
            with ZipFile(artifact) as apk:
                for name in ("lib/arm64-v8a/libMilkTower.so", "lib/arm64-v8a/libc++_shared.so",
                             "assets/fonts/Tower.otf", "assets/content/tower.json"):
                    if not apk.getinfo(name).file_size:
                        raise ValueError(f"APK 资源为空 {name}")
                if not any(p.startswith("assets/axslc/") for p in apk.namelist()):
                    raise ValueError("APK 缺少着色器")
        else:
            if args.platform == "windows":
                binary = directory / "bin/MilkTower" / config
                stage.mkdir()
                for path in [binary / "MilkTower.exe", *binary.glob("*.dll")]:
                    shutil.copy2(path, stage)
                for name in ("assets", "content"):
                    shutil.copytree(binary / name, stage / name)
                shutil.copytree(directory / "runtime/axslc", stage / "axslc")
                for name in ("content/tower.json", "assets/fonts/Tower.otf", "axslc/color_fs"):
                    if not (stage / name).is_file():
                        raise ValueError(f"Windows 包缺少 {name}")
            else:
                subprocess.run(["cmake", "--install", str(directory), "--config", config,
                                "--prefix", str(stage)], check=True)
            artifact = Path(shutil.make_archive(str(package / label), "zip", stage))
        manifest = {"version": args.version, "buildNumber": args.number, "revision": revision,
                    "platform": args.platform, "config": args.config, "file": artifact.name,
                    "sha256": hashlib.sha256(artifact.read_bytes()).hexdigest()}
        (package / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", "utf-8")
        package.rename(output)
    print(output / "manifest.json")


def check_number(folder, number, version, revision):
    for path in folder.glob("*/*/*/manifest.json"):
        previous = json.loads(path.read_text("utf-8"))
        old = previous["buildNumber"]
        if old > number or (old == number and (version, revision) !=
                           (previous["version"], previous["revision"])):
            raise ValueError(f"构建号必须递增，已有 {old}，见 {path}")


def build(root, args):
    if args.ci:
        if args.version is not None or args.number is not None:
            raise ValueError("CI 开发编号和显式发行编号请分别使用")
        args.version, args.number = preview_version(root, int(os.environ.get("GITHUB_RUN_ATTEMPT", 1)))
    engine = Path(args.ax_root or os.environ.get("AX_ROOT", root / "build/axmol")).resolve()
    suffix = {"windows": "client", "headless": args.config, "android": "android"}[args.platform]
    directory = (args.build_dir or root / "build" / suffix).resolve()
    steps = build_commands(root, args, directory, engine)
    if args.dry_run:
        for cwd, command in steps:
            print(f"[{cwd}] {subprocess.list2cmdline(command)}")
        return
    if args.platform != "headless":
        if git(engine, "rev-parse", "HEAD") != AXMOL_COMMIT:
            raise ValueError(f"请使用锁定的 Axmol 提交 {AXMOL_COMMIT}")
    revision = git(root, "rev-parse", "HEAD")
    if args.package:
        folder = root / "build/packages"
        output = folder / args.version / str(args.number) / f"{args.platform}-{args.config}"
        if output.exists():
            raise ValueError("该平台配置已打包，请递增构建号")
        check_number(folder, args.number, args.version, revision)
    if args.platform != "android":
        query = directory / ".cmake/api/v1/query/codemodel-v2"
        query.parent.mkdir(parents=True, exist_ok=True)
        query.touch()
    directory.mkdir(parents=True, exist_ok=True)
    report = {"platform": args.platform, "config": args.config, "revision": revision,
              "version": args.version, "buildNumber": args.number, "configureOnly": args.configure_only,
              "channel": "ci" if args.ci else "local", "runId": os.environ.get("GITHUB_RUN_ID"),
              "attempt": os.environ.get("GITHUB_RUN_ATTEMPT"), "steps": [], "succeeded": False}
    try:
        for cwd, command in steps:
            print(subprocess.list2cmdline(command), flush=True)
            code = subprocess.run(command, cwd=cwd, env={**os.environ, "AX_ROOT": str(engine)}).returncode
            report["steps"].append({"program": command[0], "returnCode": code})
            if code:
                raise subprocess.CalledProcessError(code, command)
        if args.package:
            archive(root, args, directory, output, revision)
        report["succeeded"] = True
    finally:
        (directory / "milk-build.json").write_text(json.dumps(report, indent=2) + "\n", "utf-8")
