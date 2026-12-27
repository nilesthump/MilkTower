"""核对项目文档、决策记录、图源预览和可选的待提交摘要。"""

from collections import Counter
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote, urlsplit
from xml.etree import ElementTree

from dependencies import source_files

TYPES = {"feat", "fix", "refactor", "perf", "docs", "test", "build", "ci", "style", "chore", "revert"}


def valid_subject(subject):
    match = re.fullmatch(r"([a-z]+)\([A-Za-z0-9_.-]+\): (.+)", subject)
    return bool(match and match[1] in TYPES and re.search(r"[\u3400-\u9fff]", match[2]))


def documents(root):
    paths = set(root.glob("*.md")) | set((root / "docs").rglob("*.md"))
    for folder in ("modules", "tests", "tools", "apps", "content", ".github"):
        paths.update((root / folder).rglob("*.md"))
    paths.update((root / "assets").glob("*.md"))
    return {p.resolve(): p.read_text("utf-8") for p in sorted(paths)}


def links(root, pages, problems):
    count = 0
    slugs = {}
    for page, data in pages.items():
        headings = re.findall(r"^#+ (.+)$", data, re.M)
        slugs[page] = {re.sub(r"[^\w\- ]", "", title.lower()).replace(" ", "-") for title in headings}
    for page, content in pages.items():
        data = re.sub(r"```.*?```", "", content, flags=re.S)
        for link in re.findall(r"\]\(([^)]+)\)", data):
            url = urlsplit(link)
            if url.scheme or url.netloc:
                continue
            count += 1
            target = (page.parent / unquote(url.path)).resolve() if url.path else page
            if not target.is_relative_to(root) or not target.exists():
                problems.append(f"{page.relative_to(root)} 缺失引用 {link}")
            elif url.fragment and target in slugs and unquote(url.fragment) not in slugs[target]:
                problems.append(f"{page.relative_to(root)} 缺失锚点 {link}")
    return count


def decisions(root, pages, problems):
    entries, coverage = Counter(), Counter()
    directory = root / "docs/adr"
    for path, text in pages.items():
        if path.parent == directory:
            entries.update(re.findall(r"^### ADR-(\d{3,}) ", text, re.M))
            if path.name.startswith("coverage-"):
                coverage.update(re.findall(r"^\| \[ADR-(\d{3,}) ", text, re.M))
    index = Counter(re.findall(r"^- \[ADR-(\d{3,}) ", pages.get(directory / "README.md", ""), re.M))
    if not entries:
        problems.append("缺少决策记录")
        return 0
    for identifier in sorted(entries.keys() | coverage.keys() | index.keys()):
        if entries[identifier] != 1 or coverage[identifier] != 1 or index[identifier] != 1:
            problems.append(f"ADR-{identifier} 原文、索引和覆盖记录应各有一项")
    if sorted(map(int, entries)) != list(range(1, len(entries) + 1)):
        problems.append("决策编号不连续")
    return len(entries)


def models(root, problems):
    folder = root / "docs/models"
    sources = Counter(p.stem for p in folder.iterdir() if p.suffix in (".mmd", ".puml"))
    previews = {p.stem: p for p in (folder / "rendered").glob("*.svg")}
    for name in sorted(sources.keys() | previews.keys()):
        if sources[name] != 1 or name not in previews:
            problems.append(f"{name} 需要一份图源和一份 SVG")
            continue
        try:
            diagram = ElementTree.parse(previews[name]).getroot()
        except ElementTree.ParseError:
            problems.append(f"{name} SVG 解析失败")
            continue
        if diagram.tag.split("}")[-1] != "svg" or not len(diagram):
            problems.append(f"{name} 预览为空或格式错误")
        for node in diagram.iter():
            if node.tag.split("}")[-1] == "script" or any(
                key.split("}")[-1] == "href" and not value.startswith("#")
                for key, value in node.attrib.items()
            ):
                problems.append(f"{name} 含脚本或外部引用")
                break
    return len(sources)


def coding(root, formatting, problems):
    files = [path for path in source_files(root) if path.suffix in (".cpp", ".hpp", ".inl")]
    for path in files:
        for name in re.findall(r"^\s*#\s*define\s+(\w+)", path.read_text("utf-8"), re.M):
            if not name.startswith("MILK_"):
                problems.append(f"{path.relative_to(root)} 自主宏缺少 MILK_ 前缀 {name}")
    if formatting:
        version = subprocess.check_output(["clang-format", "--version"], encoding="utf-8")
        if not re.search(r"\b19\.1\.7\b", version):
            raise ValueError("格式检查需要 clang-format 19.1.7")
        for offset in range(0, len(files), 40):
            batch = files[offset:offset + 40]
            result = subprocess.run(["clang-format", "--dry-run", "--Werror", *batch])
            if result.returncode:
                problems.append("clang-format 发现排版差异，见上方诊断")
    return len(files)


def audit(root, subject=None, formatting=False):
    root = root.resolve()
    pages = documents(root)
    problems = []
    if subject is not None and not valid_subject(subject):
        problems.append("摘要应包含约定的英文类型、模块及中文说明")
    return {
        "documents": len(pages), "links": links(root, pages, problems),
        "decisions": decisions(root, pages, problems), "models": models(root, problems),
        "cppFiles": coding(root, formatting, problems), "formatChecked": formatting,
        "subjectChecked": subject is not None, "violations": problems,
    }
