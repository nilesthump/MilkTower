"""统一构建入口和工程审查。运行 python tools/milk.py --help。"""

import argparse
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True

from build import build, git, next_version
from dependencies import Scan, configured_graph, configured_violations, graph_text

ROOT = Path(__file__).resolve().parents[1]


def parse(argv=None):
    cli = argparse.ArgumentParser(description=__doc__)
    commands = cli.add_subparsers(dest="task", required=True)
    compile_game = commands.add_parser("build", help="配置、构建、运行无头测试或生成平台包")
    compile_game.add_argument("platform", choices=("headless", "windows", "android"))
    compile_game.add_argument("--config", choices=("debug", "release"), default="debug")
    compile_game.add_argument("--jobs", "-j", type=int, default=3)
    compile_game.add_argument("--build-dir", type=Path)
    compile_game.add_argument("--ax-root", type=Path)
    compile_game.add_argument("-D", dest="define", action="append", default=[], metavar="KEY=VALUE")
    compile_game.add_argument("--configure-only", action="store_true")
    compile_game.add_argument("--dry-run", action="store_true")
    compile_game.add_argument("--package", action="store_true")
    compile_game.add_argument("--ci", action="store_true", help="按提交和本次重试序号生成开发编号")
    compile_game.add_argument("--version")
    compile_game.add_argument("--number", type=int)
    review = commands.add_parser("check", help="对照目标依赖、源码和可选构建证据，审查复杂度")
    review.add_argument("--build-dir", type=Path)
    review.add_argument("--output", type=Path, default=ROOT / "build/review")
    review.add_argument("--dependencies-only", action="store_true")
    review.add_argument("--strict-review", action="store_true")
    audit = commands.add_parser("audit", help="核对文档引用、决策覆盖、图源预览和自主宏")
    audit.add_argument("--subject", help="另行检查一条待提交摘要")
    audit.add_argument("--format", action="store_true", help="使用 clang-format 19.1.7 检查排版")
    changes = commands.add_parser("impact", help="依照变化和反向依赖给出计划，不执行构建")
    changes.add_argument("--base", default="HEAD")
    changes.add_argument("--path", action="append")
    changes.add_argument("--scope", choices=("auto", "full", "release"), default="auto")
    version = commands.add_parser("version", help="根据本地已有标签建议下一个月内修订号")
    version.add_argument("--month", default=datetime.now(timezone(timedelta(hours=8))).strftime("%Y.%m"))
    return cli.parse_args(argv)


def reading_plan(paths, affected):
    documents = {"AGENTS.md", "docs/index.md"}
    for path in paths:
        folder = path.partition("/")[0]
        if folder in ("docs", "modules", "tools", "tests"):
            documents.add(f"{folder}/AGENTS.md")
        if path.startswith((".github/", "tools/", "platform/", "apps/")) or "CMake" in path:
            documents.update(("docs/development/build.md", "docs/github.md"))
    if affected:
        documents.update(("docs/components.md", "docs/development/testing.md", "modules/AGENTS.md"))
    references = {
        ("MilkCore", "MilkContent"): ("architecture/battle.md", "contracts/content.md"),
        ("MilkApplication", "MilkPorts"): ("architecture/adventure.md", "contracts/session.md"),
        ("MilkNetwork", "MilkPersistence", "MilkProtocol", "MilkSaveSchema"):
            ("architecture/lan.md", "contracts/protocol.md", "architecture/recovery.md"),
        ("MilkPresentation", "MilkClientPlan", "MilkViewModel"): ("architecture/client.md",),
    }
    for owners, guides in references.items():
        if affected.intersection(owners):
            documents.update("docs/" + guide for guide in guides)
    return sorted(documents)


def impact(changes, scope, scan):
    selected, checks = set(), {"工程依赖"}
    full = scope != "auto"
    for path in changes:
        if path.startswith("docs/") or path.endswith(".md"):
            checks.add("文档、图源与相关规则案例")
        elif path.startswith(("tools/", "tests/tools/")):
            checks.add("构建工具单测")
        elif path.startswith("platform/android/"):
            checks.update(("Android 构建", "Android 设备生命周期"))
        elif path.startswith("tests/"):
            checks.add("无头回归")
            if path.startswith("tests/portable/"):
                checks.add("Android NDK 可移植向量")
        elif scan.owner(path) and not path.endswith("CMakeLists.txt"):
            selected.add(scan.owner(path))
        else:
            full = True

    graph = scan.run()
    if full or graph["violations"]:
        selected.update(scan.targets)
        checks.update(("构建工具单测", "无头回归", "双端构建", "故障与混合版本",
                       "双端手势、生命周期与局域网", "文档、图源与相关规则案例"))
    while True:
        callers = {owner for owner, links in graph["measured"].items() if selected.intersection(links)}
        if callers <= selected:
            break
        selected.update(callers)
    if selected:
        checks.update(("无头回归", "头文件独立编译", "复杂度与职责审查"))
    if "MilkTower" in selected:
        checks.update(("双端构建", "双端手势、生命周期与局域网"))
    if "MilkCore" in selected:
        checks.add("规则、回放与跨端一致性")
    if selected.intersection(("MilkNetwork", "MilkPersistence", "MilkApplication")):
        checks.add("故障与混合版本")
    if scope == "release":
        checks.add("发布包、签名、许可、安装、旧档与双方互为房主实机验收")
    return {"scope": scope, "changed": sorted(changes), "affected": sorted(selected),
            "read": reading_plan(changes, selected), "planned": sorted(checks), "executed": []}


def review_text(report):
    lines = [f'源码目标数 {len(report["measured"])}，检查违规 {len(report["violations"])} 条',
             *report["violations"]]
    lines.append("构建证据 " + ("已读取 File API" if "configured" in report else "未提供"))
    lines.extend(f'值类型人工核查 {e["where"]} {e["from"]} -> {e["to"]}'
                 for e in report["reviewValueTypes"])
    required = 0
    if "metrics" not in report:
        lines.append("未运行复杂度检查")
    else:
        metrics = report["metrics"]
        for group in ("files", "functions", "classes"):
            for record in metrics[group]:
                if not record["review"]:
                    continue
                mandatory = "required" in record["review"].values()
                required += int(mandatory)
                level = "强制审查" if mandatory else "建议审查"
                fields = " ".join(f"{k}={record[k]}" for k in record["review"])
                lines.append(f'{level} {record["path"]}:{record.get("line", 1)} '
                             f'{record.get("name", "")} {fields}')
        lines.extend("语法树需复核 " + note for note in metrics["parseNotes"])
        lines.append(f'强制审查 {required} 项，语法树需复核 {len(metrics["parseNotes"])} 处')
    return "\n".join(lines) + "\n", required


def check(root, args):
    report = Scan(root).run()
    output = args.output
    output.mkdir(parents=True, exist_ok=True)
    graphs = {"target": ("目标依赖", report["design"]),
              "source": ("源码与 CMake 声明的直接依赖", report["measured"]),
              "core-target": ("核心目标依赖", report["internalDesign"]),
              "core-source": ("核心源码直接依赖", report["internalMeasured"])}
    if args.build_dir:
        report["configured"] = configured_graph(args.build_dir, report["design"])
        if Path(report["configured"]["source"]).resolve() not in (root, root / "apps/game"):
            raise ValueError("构建目录不是当前仓库的 CMake 工程")
        for config, graph in report["configured"]["configurations"].items():
            report["violations"].extend(f"{config} {issue}" for issue in
                                        configured_violations(graph, report["design"]))
            graphs[f"configured-{Path(config).name}"] = (f"CMake 构建顺序 {config}", graph)
    if not args.dependencies_only:
        from complexity import analyze
        report["metrics"] = analyze(root)
        for item in report["metrics"]["classes"]:
            name = item["name"]
            if item["pureInterface"] and not (name.startswith("I") and name[1:2].isupper()):
                report["violations"].append(f"{item['path']} 纯接口 {name} 缺少 I 前缀")
    lines, required = review_text(report)
    for name, (title, graph) in graphs.items():
        (output / (name + ".mmd")).write_text(graph_text(graph, title), "utf-8")
    report["graphs"] = [name + ".mmd" for name in graphs]
    (output / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", "utf-8")
    (output / "report.txt").write_text(lines, "utf-8")
    print(lines, end="")
    print(output / "report.json")
    return int(bool(report["violations"]) or bool(args.strict_review and required))


def main():
    args = parse()
    if args.task == "check":
        return check(ROOT, args)
    if args.task == "audit":
        from repository import audit
        result = audit(ROOT, args.subject, args.format)
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return int(bool(result["violations"]))
    if args.task == "build":
        build(ROOT, args)
    elif args.task == "version":
        tags = git(ROOT, "tag", "--list", "v*").splitlines()
        print(next_version(tags, args.month))
    elif args.task == "impact":
        paths = args.path
        if not paths:
            tracked = git(ROOT, "diff", "--name-only", "-z", args.base, "--")
            others = git(ROOT, "ls-files", "-z", "--others", "--exclude-standard")
            paths = list(filter(None, (tracked + others).split("\0")))
        print(json.dumps(impact(paths, args.scope, Scan(ROOT)), ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.CalledProcessError, KeyError) as error:
        sys.exit(f"未完成 {error}")
