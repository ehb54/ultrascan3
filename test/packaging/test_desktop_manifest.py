"""Exercise the OL10 AT-SPI check at staging and archive verification."""
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "admin/cmake/packaging/linux/desktop_manifest.py"
MARKER = b"QT_LINUX_ACCESSIBILITY_ALWAYS_ON"


class DesktopManifestTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.stage = Path(temporary.name) / "UltraScan3"
        self.library = self.stage / "lib/libQt6Gui.so.6.12.0"
        self.library.parent.mkdir(parents=True)
        (self.stage / "bin").mkdir()
        (self.stage / "bin/us").write_bytes(b"desktop fixture")
        (self.library.parent / "libQt6Gui.so.6").symlink_to(self.library.name)
        self.archive = self.stage.parent / "desktop.tar.xz"

    def manifest(self, action, path, *flags):
        return subprocess.run(
            [sys.executable, str(SCRIPT), action, str(ROOT), str(path), *flags],
            text=True, capture_output=True,
        )

    def package(self):
        with tarfile.open(self.archive, "w:xz") as archive:
            archive.add(self.stage, arcname=self.stage.name)

    def test_enabled_bridge_is_accepted_and_hashed(self):
        # The marker can straddle a read boundary in the real Qt ELF file.
        self.library.write_bytes(b"\0" * (1024 * 1024 - 4) + MARKER)
        result = self.manifest("write", self.stage, "--require-atspi")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.package()
        result = self.manifest("verify", self.archive, "--require-atspi")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Verified 2 packaged", result.stdout)

        (self.library.parent / "libQt6Gui.so").write_bytes(MARKER)
        result = self.manifest("write", self.stage, "--require-atspi")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.package()
        result = self.manifest("verify", self.archive, "--require-atspi")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Verified 3 packaged", result.stdout)

        self.library.write_bytes(MARKER + b"modified")
        self.package()
        result = self.manifest("verify", self.archive, "--require-atspi")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("archive file inventory and hashes", result.stderr)

    def test_disabled_bridge_fails_even_with_a_matching_manifest(self):
        self.library.write_bytes(b"Qt fixture without the bridge")
        result = self.manifest("write", self.stage, "--require-atspi")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("QtGui lacks the AT-SPI bridge", result.stderr)

        result = self.manifest("write", self.stage)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.package()
        result = self.manifest("verify", self.archive, "--require-atspi")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("QtGui lacks the AT-SPI bridge", result.stderr)

    def test_missing_regular_qt_gui_is_rejected(self):
        result = self.manifest("write", self.stage, "--require-atspi")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Missing regular QtGui library", result.stderr)
