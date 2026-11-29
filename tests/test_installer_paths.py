import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("doclab_installer", Path(__file__).parents[1] / "app/installer.py")
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class DataPaths(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="cydoclab-paths-")
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name) / "portable copy"
        self.engine = self.root / "_cyinstall"
        self.receipt = self.engine / "app-install.json"
        self.guard = patch.multiple(installer, ROOT=self.root, ENGINE=self.engine, RECEIPT=self.receipt)
        self.guard.start()
        self.addCleanup(self.guard.stop)

    def managed(self, receipt, marker=None):
        self.engine.mkdir(parents=True)
        self.receipt.write_text(json.dumps(receipt), encoding="utf-8")
        if marker is not None:
            (self.engine / "portable.json").write_text(json.dumps(marker), encoding="utf-8")

    def portable(self, data="data"):
        self.managed({"app_id": "mrmybal.cydoclab", "portable": True, "install_dir": ".",
                      "paths": {"data": data}},
                     {"portable_format": 1, "app_id": "mrmybal.cydoclab"})

    def test_unmanaged_copy_keeps_existing_data_folder(self):
        self.assertEqual(installer.data_directory(), self.root / "data")

    def test_installation_uses_absolute_receipt_path(self):
        wanted = Path(self.directory.name) / "user data"
        self.managed({"paths": {"data": str(wanted)}})
        self.assertEqual(installer.data_directory(), wanted)

    def test_machine_package_uses_per_user_xdg_data(self):
        wanted = Path(self.directory.name) / "user xdg data"
        self.managed({"app_id": "mrmybal.cydoclab", "install_dir": "/opt/CyDocLab",
                      "paths": {}, "options": {}})
        with patch.object(installer, "WINDOWS", False), patch.dict(installer.os.environ, {"XDG_DATA_HOME": str(wanted)}):
            self.assertEqual(installer.data_directory(), wanted / "CyberAlien" / "CyDocLab" / "data")

    def test_portable_data_is_relative_to_the_copy(self):
        self.portable()
        self.assertEqual(installer.data_directory(), (self.root / "data").resolve())

    def test_portable_survives_moving_its_folder(self):
        self.portable()
        moved = self.root.with_name("moved copy")
        self.root.rename(moved)
        with patch.multiple(installer, ROOT=moved, ENGINE=moved / "_cyinstall",
                            RECEIPT=moved / "_cyinstall/app-install.json"):
            self.assertEqual(installer.data_directory(), (moved / "data").resolve())

    def test_portable_requires_its_marker_file(self):
        self.portable()
        (self.engine / "portable.json").unlink()
        with self.assertRaises(RuntimeError):
            installer.data_directory()

    def test_portable_rejects_a_corrupted_receipt(self):
        self.portable()
        self.receipt.write_text("invalid json")
        with self.assertRaises(RuntimeError):
            installer.data_directory()

    def test_portable_rejects_parent_escape(self):
        self.portable("../outside")
        with self.assertRaises(RuntimeError):
            installer.data_directory()

    def test_portable_rejects_absolute_data_path(self):
        self.portable(str(Path(self.directory.name) / "outside"))
        with self.assertRaises(RuntimeError):
            installer.data_directory()

    def test_portable_requires_matching_marker(self):
        self.portable()
        (self.engine / "portable.json").write_text('{"portable_format":1,"app_id":"another.app"}')
        with self.assertRaises(RuntimeError):
            installer.data_directory()


if __name__ == "__main__":
    unittest.main()
