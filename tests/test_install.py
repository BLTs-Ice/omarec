"""Exercise the release installer in a disposable home, without network or sudo."""
from hashlib import sha256
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
SCRIPT = (ROOT / "install.sh").read_text()
VERSION = re.search(r"^version=([\d.]+)$", SCRIPT, re.M).group(1)


def put(path, content, executable=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)
    if executable:
        path.chmod(0o755)


@unittest.skipIf(os.geteuid() == 0, "the installer refuses root")
class InstallTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="omarec-inst-")
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.home = self.root / "Test directory"
        self.data = self.home / "veri"
        self.current = self.home / ".local/state/omarchy/current"
        self.exe = self.home / ".local/bin/omarec"
        self.entry = self.data / "applications/omarec.desktop"
        self.link = self.data / "icons/hicolor/scalable/apps/omarec.svg"
        self.templates = self.home / ".config/omarchy/icons"
        self.log = self.root / "requests"
        self.env = {
            "HOME": str(self.home), "XDG_DATA_HOME": str(self.data),
            "TMPDIR": str(self.root), "OMARCHY_PATH": str(self.root),
            "PATH": f"{self.root}/bin:/usr/bin", "LANG": "C.UTF-8",
            "CPU": "aarch64", "FIXTURE": str(self.root)
        }
        put(self.current / "theme/colors.toml", 'accent = "#abcdef"\n')
        self.stub("pacman-conf", 'echo "$CPU"')
        self.stub("pacman", '[[ $1 == -T ]] || exit 10\n'
                            'if [[ -n $MISSING ]]; then echo qt6-svg; exit 127; fi')
        self.stub("curl", r'''echo "${!#}" >> "$FIXTURE/requests"
while [[ $1 != -o ]]; do shift; done
cp "$FIXTURE/fixture.pkg" "$2"''')
        self.stub("sudo", 'touch "$FIXTURE/sudo"; exit 99')
        self.stub("omarchy-icons-current", 'echo "${ICON_SET:-papercraft}"')
        self.stub("omarchy-theme-set-templates", r'''[[ $1 == --icons ]] || exit 9
sed -E 's/\{\{ icon_[a-z_]+ \}\}/#abcdef/g' "$4/omarec.svg.tpl" > "$3/omarec.svg"''')

        # A minimal local archive. Only replace the expected digest in this
        # disposable copy of the installer. All validation remains enabled.
        payload = self.root / "usr"
        put(payload / "bin/omarec",
            '#!/bin/bash\n[[ $1 == --version ]] || exit 11\n'
            f'echo "Omarec {VERSION}"\n', executable=True)
        put(payload / "share/icons/hicolor/256x256/apps/omarec.png", "fallback")
        put(payload / "share/licenses/omarec/LICENSE", "license")
        put(payload / "share/applications/omarec.desktop", (ROOT / "share/omarec.desktop").read_text())
        shutil.copytree(ROOT / "share/icons", payload / "share/omarec/icons")
        self.pkg = self.root / "fixture.pkg"
        subprocess.run(["bsdtar", "-cf", self.pkg, "usr"], cwd=self.root, check=True)
        digest = sha256(self.pkg.read_bytes()).hexdigest()
        self.script = self.root / "install.sh"
        modified, count = re.subn(r"checksum=[a-f0-9]{64}", f"checksum={digest}", SCRIPT)
        self.assertEqual(count, 3)
        put(self.script, modified)

    def stub(self, name, script):
        put(self.root / "bin" / name, "#!/bin/bash\nset -e\n" + script + "\n", True)

    def call(self, *args, ok=True, **env):
        result = subprocess.run(["bash", self.script, *args], env={**self.env, **env},
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=10)
        self.assertEqual(result.returncode == 0, ok, result.stdout)
        self.assertFalse((self.root / "sudo").exists())
        return result.stdout

    def test_downloads_one_matching_package_and_reinstalls(self):
        for cpu, arch in [("arm64", "aarch64"), ("armv7l", "armv7h"), ("x86_64", "x86_64")]:
            output = self.call(CPU=cpu)
            self.assertIn("Omarec installed.", output)
            self.assertEqual(self.log.read_text().splitlines(), [
                f"https://github.com/BLTs-Ice/omarec/releases/download/v{VERSION}/"
                f"omarec-{VERSION}-1-{arch}.pkg.tar.zst"
            ])
            self.log.unlink()
        self.assertTrue(os.access(self.exe, os.X_OK))
        self.assertIn(f'Exec="{self.exe}" open', self.entry.read_text())
        self.assertTrue(self.link.is_symlink())
        self.assertNotIn("{{", self.link.read_text())
        self.assertEqual(ET.parse(self.link).getroot().tag, "{http://www.w3.org/2000/svg}svg")
        self.assertTrue((self.current / "icons.revision").exists())

    def test_rejects_damage_and_unsupported_cpus_before_install(self):
        self.assertIn("Unsupported CPU architecture", self.call(CPU="riscv64", ok=False))
        self.assertFalse(self.log.exists())
        with self.pkg.open("ab") as stream:
            stream.write(b"corrupt")
        self.assertIn("SHA-256", self.call(ok=False))
        self.assertFalse(self.exe.exists())
        self.assertFalse(self.data.exists())

    def test_offline_original_and_uninstall_protect_edits(self):
        self.pkg.rename(self.root / f"omarec-{VERSION}-1-aarch64.pkg.tar.zst")
        self.call("--offline", self.root, ICON_SET="original", MISSING="1", ok=False)
        self.assertFalse(self.exe.exists())
        self.call("--offline", self.root, ICON_SET="original")
        self.assertFalse(self.log.exists())
        self.assertFalse(self.link.is_symlink())
        self.assertTrue((self.data / "icons/hicolor/256x256/apps/omarec.png").exists())
        put(self.entry, "my shortcut")
        put(self.home / "Music/Omarec/keep.txt", "sentinel")
        self.call("--offline", self.root, ok=False)
        self.call("--uninstall")
        self.assertFalse(self.exe.exists())
        self.assertEqual(self.entry.read_text(), "my shortcut")
        self.assertEqual((self.home / "Music/Omarec/keep.txt").read_text(), "sentinel")

    def test_original_icon_refreshes_on_upgrade_without_an_svg_link(self):
        self.call(ICON_SET="original")
        revision = self.current / "icons.revision"
        before = revision.read_text()
        self.call(ICON_SET="original")
        self.assertNotEqual(before, revision.read_text())
        self.assertFalse(self.link.is_symlink())
        self.assertFalse((self.current / "icons/omarec.svg").exists())

    def test_custom_icons_and_symlinks_survive(self):
        custom = self.templates / "arcade/omarec.svg.tpl"
        put(custom, "custom template")
        put(self.link, "custom SVG")
        put(self.root / "unrelated", "untouched")
        self.exe.parent.mkdir(parents=True)
        self.exe.symlink_to(self.root / "unrelated")
        self.call(ok=False)
        self.assertEqual(self.exe.read_text(), "untouched")
        self.exe.unlink()
        self.call()
        self.call("--uninstall")
        self.assertEqual(custom.read_text(), "custom template")
        self.assertEqual(self.link.read_text(), "custom SVG")
        self.assertFalse((self.templates / "papercraft/omarec.svg.tpl").exists())

    def test_existing_cmake_install_gets_only_the_icon_overlays(self):
        shutil.copytree(ROOT / "share/icons", self.data / "omarec/icons")
        put(self.exe, "source build")
        put(self.link, (ROOT / "share/omarec.svg").read_text())
        put(self.data / "icons/hicolor/256x256/apps/omarec.png", "fallback")
        self.call("--icons")
        self.assertTrue(self.link.is_symlink())
        self.assertFalse(self.log.exists())
        self.call("--uninstall")
        self.assertFalse(self.link.is_symlink())
        self.assertEqual(self.exe.read_text(), "source build")

    def test_existing_custom_template_keeps_working_after_removal(self):
        custom = self.templates / "papercraft/omarec.svg.tpl"
        put(custom, "custom template")
        rendered = self.current / "icons/omarec.svg"
        put(rendered, "my drawing")
        self.link.parent.mkdir(parents=True)
        self.link.symlink_to(rendered)
        self.call()
        self.call("--uninstall")
        self.assertEqual(self.link.read_text(), "my drawing")
        self.assertEqual(custom.read_text(), "custom template")


@unittest.skipUnless(shutil.which("omarchy-theme-set-templates"), "needs Omarchy's icon renderer")
class NativeIconTests(unittest.TestCase):
    def test_all_installed_palettes(self):
        themes = Path(os.environ.get("OMARCHY_PATH", "/usr/share/omarchy")) / "themes"
        palettes = sorted(themes.glob("*/colors.toml"))
        if not palettes:
            self.skipTest("no Omarchy palettes installed")
        with tempfile.TemporaryDirectory(prefix="omarec-icons-") as folder:
            for kind in ("papercraft", "arcade"):
                results = set()
                for palette in palettes:
                    out = Path(folder) / kind / palette.parent.name
                    out.mkdir(parents=True)
                    subprocess.run(["omarchy-theme-set-templates", "--icons", palette.parent, out,
                                    ROOT / "share/icons" / kind], env={**os.environ, "HOME": folder},
                                   check=True, timeout=10)
                    svg = out / "omarec.svg"
                    self.assertNotIn("{{", svg.read_text())
                    self.assertEqual(ET.parse(svg).getroot().tag, "{http://www.w3.org/2000/svg}svg")
                    results.add(svg.read_text())
                if len(palettes) > 1:
                    self.assertGreater(len(results), 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
