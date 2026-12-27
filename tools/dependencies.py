"""从 CMake、直接包含和可选的 File API 分别采集工程证据。"""

import json
import re
from pathlib import Path

CPP_SUFFIXES = {".hpp", ".cpp", ".inl", ".h", ".c"}


def source_files(root):
    for folder in ("modules", "apps", "tests"):
        for path in sorted((root / folder).rglob("*")):
            if "generated" in path.parts or not path.is_file():
                continue
            if path.suffix in CPP_SUFFIXES or path.name == "CMakeLists.txt":
                yield path
    yield root / "CMakeLists.txt"


def cycles(graph):
    active, done, result = [], set(), []

    def visit(node):
        if node in active:
            result.append(active[active.index(node):] + [node])
        elif node not in done:
            active.append(node)
            for dependency in sorted(graph.get(node, ())):
                visit(dependency)
            active.pop()
            done.add(node)

    for node in sorted(graph):
        visit(node)
    return result


def graph_text(graph, title):
    lines = [f"%% {title}", "flowchart TD"]
    for name, dependencies in sorted(graph.items()):
        lines.append(f"    {name}")
        lines.extend(f"    {name} --> {target}" for target in sorted(dependencies))
    return "\n".join(lines) + "\n"


def configured_violations(graph, design):
    """配置图可含传递构建边，核对目标设计的可达范围及构建环。"""
    problems = ["构建循环依赖 " + " -> ".join(loop) for loop in cycles(graph)]
    for source, built in graph.items():
        reachable = set()
        pending = [source]
        while pending:
            current = pending.pop()
            if current not in reachable:
                reachable.add(current)
                pending.extend(design.get(current, []))
        for target in sorted(set(built) - reachable):
            problems.append(f"配置依赖超出设计可达范围 {source} -> {target}")
    return problems


def configured_graph(build_dir, targets):
    """生成器给出的构建顺序可含传递边，不将其当作源码的直接包含。"""
    directory = build_dir / ".cmake/api/v1/reply"
    indexes = sorted(directory.glob("index-*.json"))
    if not indexes:
        raise ValueError(f"缺少 CMake File API 证据，请用统一入口重新配置 {build_dir}")

    def read(name):
        return json.loads((directory / name).read_text(encoding="utf-8"))

    entry = read(indexes[-1].name)["reply"].get("codemodel-v2", {})
    if "jsonFile" not in entry:
        raise ValueError("CMake 没有返回 codemodel-v2")
    model = read(entry["jsonFile"])
    configurations = {}
    for config in model["configurations"]:
        names = {target["id"]: target["name"] for target in config["targets"]}
        graph = {}
        for target in config["targets"]:
            if target["name"] in targets:
                actual = read(target["jsonFile"])
                graph[target["name"]] = sorted({
                    names[item["id"]] for item in actual.get("dependencies", ())
                    if names.get(item["id"]) in targets
                })
        if not graph:
            raise ValueError(f"构建信息没有契约中的目标 {build_dir}")
        configurations[config["name"] or "default"] = graph
    return {"source": model["paths"]["source"], "configurations": configurations}


class Scan:
    def __init__(self, root):
        self.root = root.resolve()
        self.contract = json.loads((self.root / "docs/contracts/modules.json").read_text("utf-8"))
        self.targets = self.contract["targets"]
        self.prefixes, self.headers = {}, {}
        self.graph = {}
        self.observations, self.violations, self.value_checks = [], [], []
        self.internal = self.targets.get("MilkCore", {}).get("internal", {})
        self.sections = self.targets.get("MilkCore", {}).get("sections", {})
        self.section_graph = {}
        for name, cfg in self.targets.items():
            defaults = [f'modules/{cfg["module"]}/']
            for prefix in cfg.get("sources", defaults):
                if prefix in self.prefixes:
                    raise ValueError(f"重复的源码归属 {prefix}")
                self.prefixes[prefix] = name
            for path in cfg.get("publicHeaders", []):
                self.headers[Path(path).name] = path
        for header in self.root.glob("modules/*/include/milk/**/*"):
            if header.is_file():
                relative = header.relative_to(self.root).as_posix()
                self.headers[relative.split("/include/", 1)[1]] = relative

    def owner(self, path):
        matches = (p for p in self.prefixes if p == path or (p.endswith("/") and path.startswith(p)))
        return self.prefixes.get(max(matches, key=len, default=None))

    def observe(self, owner, dependency, kind, location):
        if owner == dependency:
            return
        evidence = {"from": owner, "to": dependency, "kind": kind, "where": location}
        self.observations.append(evidence)
        cfg = self.targets[owner]
        if dependency in self.targets:
            self.graph.setdefault(owner, set()).add(dependency)
            self.graph.setdefault(dependency, set())
            permitted = dependency in cfg["allow"]
        else:
            permitted = dependency in cfg["libraries"]
        if not permitted:
            self.violations.append(f"{location} 禁止依赖 {owner} -> {dependency}")
        if kind == "include" and dependency in cfg.get("publicValuesOnly", ()):
            self.value_checks.append(evidence)

    def cmake(self, path, text):
        commands = re.compile(r"\b(add_library|add_executable|target_link_libraries)\s*\(([^)]*)\)", re.I)
        text = re.sub(r"#[^\n]*", "", text)
        for match in commands.finditer(text):
            parts = match[2].replace('"', "").replace(";", " ").split()
            if not parts:
                continue
            owner, *links = parts
            location = f"{path}:{text.count(chr(10), 0, match.start()) + 1}"
            aliases = self.contract["librariesByTarget"]
            if owner not in self.targets:
                if owner.startswith("Milk") and owner not in aliases and not owner.endswith("Tests"):
                    self.violations.append(f"{location} 未声明构建目标 {owner}")
                continue
            self.graph.setdefault(owner, set())
            if match[1].lower() == "target_link_libraries":
                for link in links:
                    if link in {"PUBLIC", "PRIVATE", "INTERFACE", "Threads::Threads", "cpp_android_spec"}:
                        continue
                    if not link.startswith("-"):
                        self.observe(owner, aliases.get(link, link), "cmake", location)

    def section(self, path):
        relative = path.removeprefix("modules/core/")
        if relative.startswith("src/"):
            group = relative.split("/")[1]
            return next((name for name in self.internal if name.lower() == group.lower()), group)
        return self.sections.get(relative, relative)

    def core_edge(self, source, target, location):
        origin, destination = self.section(source), self.section(target)
        if origin != destination:
            self.section_graph.setdefault(origin, set()).add(destination)
            self.section_graph.setdefault(destination, set())
            if destination not in self.internal.get(origin, []):
                self.violations.append(f"{location} 核心内部越界 {origin} -> {destination}")

    def resolve(self, source, owner, name):
        if name in self.headers:
            return self.headers[name]
        folder = self.root / "modules" / self.targets[owner]["module"]
        for base in ((self.root / source).parent, folder / "src", self.root):
            path = (base / name).resolve()
            if path.is_relative_to(self.root) and path.is_file():
                return path.relative_to(self.root).as_posix()
        return None

    def includes(self, source, text):
        owner = self.owner(source)
        if not owner:
            self.violations.append(f"{source} 找不到源码归属")
            return
        self.graph.setdefault(owner, set())
        text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S)
        for number, line in enumerate(text.splitlines(), 1):
            match = re.match(r'^\s*#\s*include\s*(["<])([^">]+)', line)
            if not match:
                continue
            name = match[2].replace("\\", "/")
            location = f"{source}:{number}"
            libraries = self.contract["librariesByInclude"]
            library = next((v for k, v in libraries.items() if name == k or
                            (k.endswith("/") and name.startswith(k))), None)
            if library:
                self.observe(owner, library, "include", location)
                continue
            if match[1] == "<" and "/" not in name and not name.endswith((".h", ".hpp")):
                continue
            if name in ("windows.h", "jni.h"):
                continue
            path = self.resolve(source, owner, name)
            target = self.owner(path) if path else None
            if not target:
                self.violations.append(f"{location} 未识别包含 {name}")
                continue
            if owner == target == "MilkCore":
                self.core_edge(source, path, location)
            if owner != target and self.headers.get(name) != path:
                self.violations.append(f"{location} 绕过公开头文件 {name} -> {path}")
            if "/include/" in source and "/src/" in path:
                self.violations.append(f"{location} 公开接口包含私有文件 {path}")
            self.observe(owner, target, "include", location)

    def run(self):
        for file in source_files(self.root):
            path = file.relative_to(self.root).as_posix()
            if path.startswith("tests/"):
                continue
            text = file.read_text("utf-8")
            if file.name == "CMakeLists.txt":
                self.cmake(path, text)
            else:
                self.includes(path, text)

        design = {name: cfg["allow"] for name, cfg in self.targets.items()}
        for owner, links in design.items():
            for target in links:
                if target not in design:
                    self.violations.append(f"目标清单中 {owner} 指向未知目标 {target}")
        for title, graph in (("目标", design), ("源码", self.graph),
                             ("核心目标", self.internal), ("核心源码", self.section_graph)):
            for cycle in cycles(graph):
                self.violations.append(f"{title}循环依赖 " + " -> ".join(cycle))
        return {
            "design": design, "internalDesign": self.internal,
            "measured": {k: sorted(v) for k, v in self.graph.items()},
            "internalMeasured": {k: sorted(v) for k, v in self.section_graph.items()},
            "observations": self.observations, "violations": self.violations,
            "reviewValueTypes": self.value_checks,
        }
