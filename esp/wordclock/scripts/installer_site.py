"""Builds the browser installer site (GitHub Pages) from the chip builds.

Reads PlatformIO's project metadata (`pio project metadata -e esp32 -e esp32s3 -e esp32c3 --json-output-path F`),
so the flash offsets are the build's own, never typed here. Writes into OUT: the page from installer/, the
clock face's styles from web/app.css, the files for each chip under firmware/<env>/, and the ESP Web Tools
manifest.json.

    python3 installer_site.py METADATA_JSON OUT
"""
import json
import os
import shutil
import subprocess
import sys

CHIP_FAMILIES = {"esp32": "ESP32", "esp32s3": "ESP32-S3", "esp32c3": "ESP32-C3"}
ENV_ORDER = ["esp32", "esp32s3", "esp32c3"]
BOOT_FILES = ["bootloader", "partition table", "boot_app0"]  # without them an erased board doesn't start

_here = os.path.dirname(os.path.abspath(__file__))
_repo = os.path.abspath(os.path.join(_here, "..", "..", ".."))


def _copy(source, target):
    if not os.path.isfile(source):
        raise FileNotFoundError("installer_site.py: %s is missing; was the chip built?" % source)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copyfile(source, target)


def build_site(metadata, version, commit, out, page_dir, web_dir):
    unknown = sorted(set(metadata) - set(CHIP_FAMILIES))
    if unknown:
        raise ValueError("installer_site.py does not know the chip family of %s" % ", ".join(unknown))
    missing = [e for e in ENV_ORDER if e not in metadata]
    if missing:
        raise ValueError("installer_site.py: no build for %s; the page offers every chip" % ", ".join(missing))
    for env in ENV_ORDER:
        if len(metadata[env]["extra"]["flash_images"]) != len(BOOT_FILES):
            raise ValueError("installer_site.py: %s should have %d files before the app (%s)"
                             % (env, len(BOOT_FILES), ", ".join(BOOT_FILES)))

    os.makedirs(out, exist_ok=True)
    for name in os.listdir(page_dir):
        if os.path.isfile(os.path.join(page_dir, name)) and not name.startswith("."):
            _copy(os.path.join(page_dir, name), os.path.join(out, name))
    _copy(os.path.join(web_dir, "app.css"), os.path.join(out, "app.css"))

    builds = []
    for env in ENV_ORDER:
        data = metadata[env]
        images = [(i["offset"], i["path"]) for i in data["extra"]["flash_images"]]
        images.append((data["extra"]["application_offset"], os.path.splitext(data["prog_path"])[0] + ".bin"))
        parts = []
        for offset, source in images:
            path = "firmware/%s/%s" % (env, os.path.basename(source))
            _copy(source, os.path.join(out, path))
            parts.append({"path": path, "offset": int(offset, 16)})
        builds.append({"chipFamily": CHIP_FAMILIES[env], "parts": parts})

    manifest = {
        "name": "Word Clock",
        "version": "%s (develop %s)" % (version, commit[:7]),
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": builds,
    }
    with open(os.path.join(out, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=2)
    return manifest


def main(argv):
    if len(argv) != 3:
        sys.exit(__doc__)
    with open(argv[1]) as f:
        metadata = json.load(f)
    with open(os.path.join(_repo, "VERSION")) as f:
        version = f.read().strip()
    commit = os.environ.get("GITHUB_SHA") or subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=_repo, text=True).strip()
    manifest = build_site(metadata, version, commit, argv[2], os.path.join(_repo, "installer"), os.path.join(_repo, "web"))
    print("Installer site for %s in %s" % (manifest["version"], argv[2]))


if __name__ == "__main__":
    main(sys.argv)
