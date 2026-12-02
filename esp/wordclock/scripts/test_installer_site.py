import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import installer_site  # noqa: E402

_repo = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))


def _write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return path


class BuildSiteTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        boot_app0 = _write(os.path.join(self.tmp, "framework", "boot_app0.bin"), b"otadata")
        self.metadata = {}
        for env, boot in (("esp32", "0x1000"), ("esp32s3", "0x0000"), ("esp32c3", "0x0000")):
            build = os.path.join(self.tmp, "build", env)
            _write(os.path.join(build, "bootloader.bin"), b"boot-" + env.encode())
            _write(os.path.join(build, "partitions.bin"), b"parts-" + env.encode())
            _write(os.path.join(build, "firmware.bin"), b"app-" + env.encode())
            self.metadata[env] = {
                "prog_path": os.path.join(build, "firmware.elf"),
                "extra": {
                    "flash_images": [
                        {"offset": boot, "path": os.path.join(build, "bootloader.bin")},
                        {"offset": "0x8000", "path": os.path.join(build, "partitions.bin")},
                        {"offset": "0xe000", "path": boot_app0},
                    ],
                    "application_offset": "0x10000",
                },
            }
        self.page = os.path.join(self.tmp, "page")
        _write(os.path.join(self.page, "index.html"), b"<html>install</html>")
        _write(os.path.join(self.page, "installer.js"), b"// js")
        self.web = os.path.join(self.tmp, "web")
        _write(os.path.join(self.web, "app.css"), b".cell{}")
        self.out = os.path.join(self.tmp, "site")

    def build(self, metadata=None):
        return installer_site.build_site(metadata or self.metadata, "1.2.3", "abc1234def", self.out, self.page, self.web)

    def test_manifest_names_the_build(self):
        m = self.build()
        self.assertEqual(m["name"], "Word Clock")
        self.assertEqual(m["version"], "1.2.3 (develop abc1234)")
        self.assertIs(m["new_install_prompt_erase"], True)
        self.assertEqual(m["new_install_improv_wait_time"], 0)
        with open(os.path.join(self.out, "manifest.json")) as f:
            self.assertEqual(json.load(f), m)

    def test_one_build_per_chip_family(self):
        self.assertEqual([b["chipFamily"] for b in self.build()["builds"]], ["ESP32", "ESP32-S3", "ESP32-C3"])

    def test_offsets_come_from_the_metadata(self):
        builds = self.build()["builds"]
        self.assertEqual([p["offset"] for p in builds[0]["parts"]], [4096, 32768, 57344, 65536])
        self.assertEqual([p["offset"] for p in builds[2]["parts"]], [0, 32768, 57344, 65536])

    def test_every_part_is_in_the_site_with_its_bytes(self):
        for build in self.build()["builds"]:
            sources = [i["path"] for i in self.metadata_for(build)["extra"]["flash_images"]]
            sources.append(self.metadata_for(build)["prog_path"][:-4] + ".bin")
            for part, source in zip(build["parts"], sources):
                self.assertFalse(part["path"].startswith("/"))
                with open(os.path.join(self.out, part["path"]), "rb") as a, open(source, "rb") as b:
                    self.assertEqual(a.read(), b.read())

    def metadata_for(self, build):
        env = {"ESP32": "esp32", "ESP32-S3": "esp32s3", "ESP32-C3": "esp32c3"}[build["chipFamily"]]
        return self.metadata[env]

    def test_page_and_face_styles_are_copied(self):
        self.build()
        for name, data in (("index.html", b"<html>install</html>"), ("installer.js", b"// js"), ("app.css", b".cell{}")):
            with open(os.path.join(self.out, name), "rb") as f:
                self.assertEqual(f.read(), data)

    def test_unknown_chip_is_refused(self):
        self.metadata["esp32s2"] = self.metadata["esp32"]
        with self.assertRaises(ValueError):
            self.build()

    def test_missing_chip_is_refused(self):
        del self.metadata["esp32c3"]
        with self.assertRaises(ValueError):
            self.build()

    def test_chip_without_its_boot_files_is_refused(self):
        self.metadata["esp32s3"]["extra"]["flash_images"] = []
        with self.assertRaises(ValueError):
            self.build()

    def test_missing_file_is_refused(self):
        os.remove(os.path.join(self.tmp, "build", "esp32c3", "firmware.bin"))
        with self.assertRaises(FileNotFoundError):
            self.build()


class FaceMatchesTheClockPageTest(unittest.TestCase):
    """The installer's face is a copy of the clock page's: the letters and words must stay the same."""

    BLOCKS = (("const ROWS = [", "\n  ];"), ("const WORDS = {", "\n  };"),
              ("function minutesWord(", "\n  }\n"), ("function wordsFor(", "\n  }\n"))

    def block(self, path, start, end):
        with open(path) as f:
            text = f.read()
        at = text.index(start)
        return text[at:text.index(end, at)]

    def test_letters_words_and_rules_match(self):
        app = os.path.join(_repo, "web", "app.js")
        installer = os.path.join(_repo, "installer", "installer.js")
        for start, end in self.BLOCKS:
            self.assertEqual(self.block(installer, start, end), self.block(app, start, end))


if __name__ == "__main__":
    unittest.main()
