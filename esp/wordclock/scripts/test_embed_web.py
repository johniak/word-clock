"""Tests for embed_web.py. Run: python3 -m unittest esp/wordclock/scripts/test_embed_web.py"""
import gzip
import os
import re
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import embed_web  # noqa: E402

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
WEB = os.path.join(REPO, "web")


def parse(header):
    """{path: (content type, bytes)} from a generated web_assets.h."""
    arrays = {name: bytes(int(b, 16) for b in re.findall(r"0x[0-9a-f]{2}", body))
              for name, body in re.findall(r"static const uint8_t (\w+)\[\] = \{(.*?)\};", header, re.S)}
    return {path: (ctype, arrays[name])
            for path, ctype, name in re.findall(r'\{"([^"]+)", "([^"]+)", (\w+), sizeof \w+\}', header)}


class EmbedWebTest(unittest.TestCase):
    def build(self, web=WEB, version_text="1.2.3\n"):
        out = tempfile.mkdtemp()
        version_file = os.path.join(out, "VERSION")
        with open(version_file, "w") as f:
            f.write(version_text)
        embed_web.build(web, version_file, out)
        with open(os.path.join(out, "web_assets.h")) as f:
            assets = f.read()
        with open(os.path.join(out, "version.h")) as f:
            version = f.read()
        return assets, version

    def test_every_web_file_is_listed_with_its_type(self):
        assets = parse(self.build()[0])
        self.assertEqual(sorted(assets), sorted("/" + n for n in os.listdir(WEB) if not n.startswith(".")))
        self.assertEqual(assets["/index.html"][0], "text/html; charset=utf-8")
        self.assertEqual(assets["/app.css"][0], "text/css; charset=utf-8")
        self.assertEqual(assets["/app.js"][0], "text/javascript; charset=utf-8")
        self.assertIn("WEB_ASSET_COUNT = %d;" % len(assets), self.build()[0])

    def test_bytes_gunzip_to_the_source(self):
        for path, (_, data) in parse(self.build()[0]).items():
            with open(os.path.join(WEB, path.lstrip("/")), "rb") as f:
                self.assertEqual(gzip.decompress(data), f.read(), path)

    def test_same_input_gives_same_output(self):
        self.assertEqual(self.build(), self.build())

    def test_version_header_matches_VERSION(self):
        self.assertIn('#define WC_VERSION "1.2.3"', self.build()[1])

    def test_a_version_that_could_break_out_of_the_string_is_refused(self):
        with self.assertRaises(ValueError):
            self.build(version_text='1.0"; evil(); "\n')

    def test_a_file_type_it_does_not_know_is_refused(self):
        web = tempfile.mkdtemp()
        with open(os.path.join(web, "index.html"), "w") as f:
            f.write("<p>hi</p>")
        with open(os.path.join(web, "notes.xyz"), "w") as f:
            f.write("?")
        with self.assertRaises(ValueError):
            self.build(web=web)

    def test_unchanged_output_is_not_rewritten(self):
        # Rewriting the header on every build would recompile everything that includes it
        out = tempfile.mkdtemp()
        version_file = os.path.join(out, "VERSION")
        with open(version_file, "w") as f:
            f.write("1.2.3\n")
        embed_web.build(WEB, version_file, out)
        target = os.path.join(out, "web_assets.h")
        os.utime(target, (1, 1))
        embed_web.build(WEB, version_file, out)
        self.assertEqual(os.path.getmtime(target), 1)


if __name__ == "__main__":
    unittest.main()
