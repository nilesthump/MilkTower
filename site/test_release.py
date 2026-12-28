"""模拟正式 Release 及 SHA256SUMS.txt，验证平台选择和不完整附件拒绝。"""

import unittest

from release import manifest


class ReleaseTests(unittest.TestCase):
    version = "v2026.12.0"

    def package(self, platform, number):
        suffix = "zip" if platform == "windows" else "apk"
        name = f"MilkTower-{self.version}-b{number}-{platform}-release.{suffix}"
        return dict(name=name, label=f"{name} · build {number}", state="uploaded", size=512,
                    digest="sha256:" + "a" * 64)

    def setUp(self):
        self.win = self.package("windows", 1701)
        self.apk = self.package("android", 1702)
        self.release = dict(tag_name=self.version, draft=False, prerelease=False,
                            assets=[self.win, self.apk])
        self.sums = "".join("a" * 64 + "  " + asset["name"] + "\n" for asset in self.release["assets"])

    def test_supported_platforms_only(self):
        self.assertEqual(manifest(self.version, self.release, self.sums),
                         {"version": self.version, "builds": {"windows": 1701, "android": 1702}})
        for index, platform in enumerate(("windows", "android")):
            single = self.release | {"assets": [self.release["assets"][index]]}
            data = manifest(self.version, single, self.sums.splitlines()[index])
            self.assertEqual(data["builds"], {platform: 1701 + index})

    def test_rejects_unpublished_mismatched_and_invalid_versions(self):
        for change in (dict(draft=True), dict(prerelease=True), dict(tag_name="v2026.12.1")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                manifest(self.version, self.release | change, self.sums)
        for version in ("v2026.00.0", "v2026.12.65536", "v2026.12.01", "v2027.01.0"):
            with self.subTest(version=version), self.assertRaises(ValueError):
                manifest(version, self.release | {"tag_name": version}, self.sums)

    def test_rejects_invalid_assets_even_with_another_valid_platform(self):
        for change in (dict(state="new"), dict(size=0), dict(digest=None),
                       dict(label=None), dict(label=self.win["name"] + " · build 1702")):
            release = self.release | {"assets": [self.win | change, self.apk]}
            with self.subTest(change=change), self.assertRaises(ValueError):
                manifest(self.version, release, self.sums)
        for assets in ([self.win], [self.win, self.win, self.apk], []):
            with self.assertRaises(ValueError):
                manifest(self.version, self.release | {"assets": assets}, self.sums)

    def test_rejects_bad_checksums(self):
        for sums in (self.sums[:64], self.sums * 2, self.sums.splitlines()[0],
                     self.sums.replace("a" * 64, "b" * 64)):
            with self.assertRaises(ValueError):
                manifest(self.version, self.release, sums)

    def test_only_unambiguous_release_packages(self):
        for asset in (self.package("windows", 2147483648), self.package("windows", 0),
                      {"name": "MilkTower-v2026.12.0-b1701-android-debug.apk"}):
            with self.assertRaises(ValueError):
                manifest(self.version, self.release | {"assets": [asset]}, "a" * 64 + "  " + asset["name"])
        second = self.package("windows", 1703)
        self.release["assets"].append(second)
        with self.assertRaises(ValueError):
            manifest(self.version, self.release, self.sums + "a" * 64 + "  " + second["name"])


if __name__ == "__main__":
    unittest.main()
