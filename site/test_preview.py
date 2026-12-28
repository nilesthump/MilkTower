"""在临时目录验证试玩包、下载入口及首次版本基线。"""

import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

import preview


class PreviewTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.revision = "a" * 40
        self.expiry = "2099-01-01T00:00:00Z"
        self.windows = self.package("windows")
        self.android = self.package("android")

    def package(self, name, **changes):
        path = self.root / (name + ".zip")
        metadata, binary, config = preview.ARCHIVES[name]
        report = dict(platform=name, config=config, channel="ci", succeeded=True, configureOnly=False,
                      version="v2026.12.0", buildNumber=1701, revision=self.revision, runId="7")
        with ZipFile(path, "w") as archive:
            archive.writestr(metadata, json.dumps(report | changes))
            archive.writestr(binary, b"sample")
        return path, "10" if name == "windows" else "11"

    def test_matching_archives_and_downloads(self):
        data = preview.manifest(self.windows, self.android, self.expiry)
        self.assertEqual((data["version"], data["buildNumber"]), ("v2026.12.0", 1701))
        self.assertEqual(data["revision"], self.revision)
        self.assertEqual(data["downloads"]["android"], {"run": "7", "artifact": "11"})

    def test_failed_wrong_platform_mixed_or_invalid_packages(self):
        for change in (dict(succeeded=False), dict(platform="windows"), dict(buildNumber=1702),
                       dict(version="v2027.01.0"), dict(revision="0" * 40), dict(runId="bad")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                preview.manifest(self.windows, self.package("android", **change), self.expiry)

    def test_rejects_unsupported_patch_in_both_archives(self):
        args = dict(version="v2026.12.65536")
        with self.assertRaisesRegex(ValueError, "修订号"):
            preview.manifest(self.package("windows", **args), self.package("android", **args), self.expiry)

    def test_preview_never_publishes_a_version_by_default(self):
        data = preview.manifest(self.windows, self.android, self.expiry)
        preview.save(self.root, data)
        self.assertFalse((self.root / "version.json").exists())
        self.assertEqual(json.loads((self.root / "preview.json").read_text()), data)

    def test_initial_version_is_exclusive_and_isolated_from_previews(self):
        data = preview.manifest(self.windows, self.android, self.expiry)
        preview.save(self.root, data, initial_version=True)
        version = self.root / "version.json"
        baseline = version.read_bytes()
        self.assertEqual(json.loads(baseline),
                         {"version": "v2026.12.0", "builds": {"windows": 1701, "android": 1701}})
        newer = data | {"buildNumber": 1702}
        with self.assertRaises(FileExistsError):
            preview.save(self.root, newer, initial_version=True)
        self.assertEqual(json.loads((self.root / "preview.json").read_text()), data)
        preview.save(self.root, newer)
        self.assertEqual(json.loads((self.root / "preview.json").read_text()), newer)
        self.assertEqual(version.read_bytes(), baseline)

    def test_expired_links(self):
        with self.assertRaisesRegex(ValueError, "过期"):
            preview.manifest(self.windows, self.android, "2020-01-01T00:00:00Z")


if __name__ == "__main__":
    unittest.main()
