"""隔离构建计划、依赖违规、语法树指标和包内容检查，不启动平台构建。"""

import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from build import archive, build_commands, check_number, check_version, next_version, preview_version
from complexity import analyze, flags
from dependencies import Scan, configured_graph, configured_violations, cycles
from milk import impact, parse
from repository import audit, valid_subject


class WorkTree(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.copy("CMakeLists.txt", "add_library(MilkCore STATIC)\nadd_library(MilkApplication STATIC)\n")
        contract = (ROOT / "docs/contracts/modules.json").read_text("utf-8")
        self.copy("docs/contracts/modules.json", contract)

    def copy(self, path, data):
        dest = self.root / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(data, "utf-8")
        return dest


class BuildPlan(WorkTree):
    def commands(self, platform, *options):
        args = parse(["build", platform, *options])
        return [cmd for _, cmd in build_commands(self.root, args, self.root / "binary", self.root)]

    def test_platforms(self):
        steps = self.commands("headless", "--config", "release")
        self.assertIn("release", steps[0])
        self.assertEqual(steps[-1][0], "ctest")
        self.assertIn("all_verify_interface_header_sets", steps[-2])
        self.assertEqual(len(self.commands("headless", "--configure-only")), 1)
        self.assertIn("MilkTower", self.commands("windows")[-1])
        configure = self.commands("windows", "--version", "v2026.12.0", "--number", "1701")[0]
        self.assertIn("-DMILK_APP_VERSION=v2026.12.0", configure)
        self.assertIn("-DMILK_BUILD_NUMBER=1701", configure)
        self.assertIn("-UMILK_APP_VERSION", self.commands("windows")[0])
        android, = self.commands("android", "--version", "v2026.12.0", "--number", "30")
        self.assertIn("-PmilkVersion=v2026.12.0", android)
        self.assertIn("-PmilkBuildNumber=30", android)
        self.assertIn(":app:assembleDebug", android)

    def test_calendar_and_rebuild_numbers(self):
        tags = ["v2026.11.3", "v2026.12.0", "v2026.12.1", "unrelated"]
        self.assertEqual(next_version(tags, "2026.12"), "v2026.12.2")
        self.assertEqual(next_version(tags, "2027.01"), "v2027.01.0")
        for version, number in (("v2026.00.0", 10), ("v2026.01.02", 10),
                                ("v2026.01.1", 0), (None, 1)):
            with self.assertRaises(ValueError):
                check_version(version, number)
        self.copy("v2026.11.1/10/windows/manifest.json",
                  json.dumps({"version": "v2026.11.1", "revision": "abc", "buildNumber": 10}))
        check_number(self.root, 10, "v2026.11.1", "abc")
        check_number(self.root, 11, "v2026.11.1", "abc")
        with self.assertRaises(ValueError):
            check_number(self.root, 10, "v2026.11.1", "other")
        with self.assertRaises(ValueError):
            check_number(self.root, 9, "v2026.12.0", "new")

    @patch.dict("os.environ", {"GITHUB_REF": "refs/heads/main", "GITHUB_EVENT_NAME": "push"})
    def test_one_commit_preview_rebuild_preserves_both_numbers(self):
        with patch("build.git", side_effect=["false", "v2026.12.0+1701"]):
            self.assertEqual(preview_version(self.root, 1), ("v2026.12.0", 1701))
        with patch("build.git", side_effect=["false", "v2026.12.0+0"]), self.assertRaises(ValueError):
            preview_version(self.root, 1)

    @patch.dict("os.environ", {"GITHUB_EVENT_NAME": "pull_request"})
    def test_ci_identity_tracks_first_parent_and_attempt(self):
        # 2025-12-31 16:00 UTC 在上海已进入下个月。
        with patch("build.git", side_effect=["false", "1767196800", "v2026.01.0", "42"]):
            version, number = preview_version(self.root, 2)
        self.assertEqual((version, number), ("v2026.01.1", 4202))
        with patch("build.git", return_value="true"), self.assertRaises(ValueError):
            preview_version(self.root, 1)
        with patch("build.git", return_value="false"), self.assertRaises(ValueError):
            preview_version(self.root, 100)

    def test_windows_package_contains_runtime_files_and_real_shader(self):
        args = parse(["build", "windows", "--config", "release", "--package",
                      "--version", "v2026.02.1", "--number", "22"])
        for name in ("MilkTower.exe", "client.dll", "content/tower.json", "assets/fonts/Tower.otf"):
            self.copy(f"bin/MilkTower/Release/{name}", "sample")
        self.copy("runtime/axslc/color_fs", "shader")
        output = self.root / "out"
        archive(self.root, args, self.root, output, "abc")
        with ZipFile(next(output.glob("*.zip"))) as package:
            self.assertIn("client.dll", package.namelist())
            self.assertEqual(package.read("axslc/color_fs"), b"shader")

    def test_android_staging_checks_metadata_and_entries(self):
        args = parse(["build", "android", "--package", "--version", "v2026.02.1", "--number", "22"])
        variant = "platform/android/app/build/outputs/apk/debug"
        metadata = {"elements": [{"outputFile": "unit.apk", "versionName": args.version,
                                  "versionCode": args.number}]}
        self.copy(f"{variant}/output-metadata.json", json.dumps(metadata))
        with ZipFile(self.root / variant / "unit.apk", "w") as apk:
            for name in ("lib/arm64-v8a/libMilkTower.so", "lib/arm64-v8a/libc++_shared.so",
                         "assets/content/tower.json", "assets/fonts/Tower.otf", "assets/axslc/demo"):
                apk.writestr(name, "test")
        output = self.root / "out"
        archive(self.root, args, self.root, output, "abc")
        data = json.loads((output / "manifest.json").read_text("utf-8"))
        self.assertTrue((output / data["file"]).is_file())
        self.assertEqual(len(data["sha256"]), 64)
        args.number = 23
        with self.assertRaises(ValueError):
            archive(self.root, args, self.root, self.root / "bad", "abc")
        self.assertFalse((self.root / "bad").exists())


class Governance(WorkTree):
    def test_repository_rejects_stale_links_decisions_and_unpaired_previews(self):
        self.copy("docs/adr/engineering.md", "### ADR-001 标题\n")
        self.copy("docs/adr/README.md", "- [ADR-001 标题](engineering.md#adr-001-标题)\n")
        self.copy("docs/adr/coverage-example.md", "| [ADR-001 标题](engineering.md#adr-001-标题) |\n")
        self.copy("docs/models/model.mmd", "flowchart TD\n")
        picture = self.copy("docs/models/rendered/model.svg", "<svg><g/></svg>")
        self.assertFalse(audit(self.root)["violations"])
        picture.unlink()
        self.copy("docs/adr/coverage-example.md", "[missing](deleted.md)\n")
        self.copy("modules/core/src/rules/Bad.hpp", "#define INTERNAL_GLOBAL 1\n")
        findings = audit(self.root)["violations"]
        for label in ("deleted.md", "ADR-001", "model", "INTERNAL_GLOBAL"):
            self.assertTrue(any(label in item for item in findings))

    def test_commit_summary_is_checked_without_writing_to_git(self):
        self.assertTrue(valid_subject("feat(lan): 支持重连"))
        self.assertFalse(valid_subject("update"))
        self.assertFalse(valid_subject("feat(lan): add feature"))
        self.assertFalse(valid_subject("misc(core): 调整参数"))

    def test_forbidden_edge_and_cycle_are_located(self):
        self.copy("modules/core/include/milk/core/Battle.hpp", "")
        self.copy("modules/application/include/milk/application/Run.hpp", '#include "milk/core/Battle.hpp"')
        self.copy("modules/core/src/battle/Fake.cpp", '// 注释\n#include "milk/application/Run.hpp"\n')
        data = Scan(self.root).run()
        self.assertTrue(any("Fake.cpp:2" in issue for issue in data["violations"]))
        self.assertTrue(any("循环" in issue for issue in data["violations"]))
        self.assertEqual(data["design"]["MilkCore"], [])
        self.assertEqual(data["measured"]["MilkCore"], ["MilkApplication"])
        self.assertFalse(cycles({"x": ["y"], "y": []}))

    def test_private_header_and_forbidden_library(self):
        self.copy("modules/core/src/effect/Hidden.hpp", "")
        self.copy("modules/application/src/Bad.cpp",
                  '#include "../../core/src/effect/Hidden.hpp"\n#include <sqlite3.h>')
        data = Scan(self.root).run()
        self.assertTrue(any("绕过公开头" in issue for issue in data["violations"]))
        self.assertTrue(any("SQLite" in issue for issue in data["violations"]))

    def test_core_subsystems_cannot_depend_on_battle(self):
        self.copy("modules/core/src/battle/X.hpp", "")
        self.copy("modules/core/src/effect/Y.cpp", '#include "battle/X.hpp"')
        data = Scan(self.root).run()
        self.assertTrue(any("Effect -> Battle" in issue for issue in data["violations"]))

    def test_impact_uses_reverse_dependencies_and_expands_unknown_changes(self):
        self.copy("CMakeLists.txt", "target_link_libraries(MilkApplication PUBLIC MilkCore)")
        core = impact(["modules/core/src/rules/Test.cpp"], "auto", Scan(self.root))
        self.assertIn("MilkApplication", core["affected"])
        self.assertIn("docs/architecture/battle.md", core["read"])
        self.assertIn("modules/AGENTS.md", core["read"])
        self.assertTrue(all((ROOT / path).is_file() for path in core["read"]))
        docs = impact(["docs/index.md"], "auto", Scan(self.root))
        self.assertNotIn("无头回归", docs["planned"])
        self.assertIn("docs/AGENTS.md", docs["read"])
        self.assertNotIn("docs/architecture/battle.md", docs["read"])
        unknown = impact(["unknown.xyz"], "auto", Scan(self.root))
        self.assertIn("双端构建", unknown["planned"])
        self.assertEqual(unknown["executed"], [])

    def test_configured_graph_allows_transitive_dependencies_but_flags_excess(self):
        design = {"App": ["Library"], "Library": ["Core"], "Core": []}
        self.assertEqual(configured_violations({"App": ["Core"]}, design), [])
        issues = configured_violations({"Core": ["App"]}, design)
        self.assertTrue(any("Core -> App" in issue for issue in issues))

    def test_file_api_absence_never_fabricates_configured_graph(self):
        with self.assertRaises(ValueError):
            configured_graph(self.root, {"MilkCore"})

    def test_interface_analysis_excludes_destructors_and_concrete_methods(self):
        self.copy("modules/ports/include/milk/ports/Examples.hpp", """
            class IWriter { public: virtual ~IWriter() = default; virtual void save() = 0; };
            class Mixed { public: virtual void save() = 0; void open() {} };
            class Concrete { public: void save(); };
            struct Record { int count = 0; };
        """)
        kinds = {c["name"]: c["pureInterface"] for c in analyze(self.root)["classes"]}
        self.assertEqual(kinds, {"IWriter": True, "Mixed": False, "Concrete": False, "Record": False})

    def test_complexity_uses_syntax_instead_of_comments(self):
        self.copy("modules/core/src/rules/Metric.cpp", """
            struct Data { int a, b; };
            class Parent { public: void run(); };
            class Child : public Parent { public: void apply(); private: int a, b; };
            int f(int a, int b) {
                // if(x || y) return 0;
                if (a && b) { while (a) { --a; } }
                return b;
            }
        """)
        metrics = analyze(self.root)
        fn, = metrics["functions"]
        self.assertEqual((fn["parameters"], fn["complexity"], fn["nesting"]), (2, 4, 2))
        self.assertTrue(metrics["classes"][0]["dataOnly"])
        child = metrics["classes"][-1]
        self.assertEqual((child["publicMethods"], child["fields"], child["inheritance"]), (1, 2, 1))
        self.assertEqual(flags({"n": 50}, {"n": (50, 100)})["n"], "suggested")
        self.assertEqual(flags({"n": 101}, {"n": (50, 100)})["n"], "required")


if __name__ == "__main__":
    unittest.main()
