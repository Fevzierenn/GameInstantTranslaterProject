"""Offline boundary/metadata tests; no downloads, install or model inference."""

import importlib.util
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


SPEC = importlib.util.spec_from_file_location(
    "ocr_candidate_supply", Path(__file__).resolve().parents[1] / "tools/ocr_candidate_supply.py")
supply = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(supply)


class Response(io.BytesIO):
    def __init__(self, content, content_length=None):
        super().__init__(content)
        self.headers = {} if content_length is None else {"Content-Length": str(content_length)}

    def geturl(self):
        return "https://files.pythonhosted.org/test.whl"


class SupplyTests(unittest.TestCase):
    def test_reject_wrong_abi_host(self):
        with patch.object(supply.sysconfig, "get_platform", return_value="linux-x86_64"):
            with self.assertRaises(supply.SupplyError):
                supply.check_host()

    def test_cp314_standard_accepts_only_compatible_wheel(self):
        from pip._vendor.packaging.tags import Tag
        constraints = [supply.Requirement("sample==1.2")]
        files = [{"filename": name, "packagetype": "bdist_wheel"} for name in (
            "sample-1.2-cp314-cp314t-win_amd64.whl",
            "sample-1.2-cp313-cp313-win_amd64.whl",
            "sample-1.2-cp314-cp314-win_amd64.whl")]
        selected = supply.compatible_wheel(files, constraints, [Tag("cp314", "cp314", "win_amd64")])
        self.assertEqual(selected["filename"], files[-1]["filename"])

    def test_version_and_python_requirement_are_not_replaced(self):
        from pip._vendor.packaging.tags import Tag
        files = [{"filename": "sample-1.3-py3-none-any.whl", "packagetype": "bdist_wheel"},
                 {"filename": "sample-1.2-py3-none-any.whl", "packagetype": "bdist_wheel", "requires_python": "<3.14"}]
        self.assertIsNone(supply.compatible_wheel(files, [supply.Requirement("sample==1.2")],
                                                 [Tag("py3", "none", "any")]))

    def test_inactive_extra_does_not_change_dependency_closure(self):
        requirements = supply.active_requirements({"requires_dist": ["numpy>=2", "onnxruntime[gpu]; extra == 'gpu'"]})
        self.assertEqual([item.name for item in requirements], ["numpy"])

    def test_active_dependency_extras_stop_instead_of_silent_replacement(self):
        with self.assertRaises(supply.SupplyError):
            supply.active_requirements({"requires_dist": ["sample[alternate]"]})

    def test_cached_corruption_stops_without_download(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "bad.whl").write_bytes(b"bad")
            acquisition = supply.Acquisition(root, 20)
            with patch.object(acquisition.opener, "open") as opener:
                with self.assertRaises(supply.SupplyError):
                    acquisition.fetch("https://pypi.org/bad", "bad.whl", sha256=supply.digest(b"good"))
                opener.assert_not_called()

    def test_declared_size_over_remaining_budget_stops_before_request(self):
        with tempfile.TemporaryDirectory() as temporary:
            acquisition = supply.Acquisition(Path(temporary), 10)
            with patch.object(acquisition.opener, "open") as opener:
                with self.assertRaises(supply.SupplyError):
                    acquisition.fetch("https://pypi.org/test", "test", expected_size=11)
                opener.assert_not_called()

    def test_unknown_length_cannot_consume_over_hard_byte_cap(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            acquisition = supply.Acquisition(root, 10)
            response = Response(b"0123456789EXTRA")
            with patch.object(acquisition.opener, "open", return_value=response):
                with self.assertRaises(supply.SupplyError):
                    acquisition.fetch("https://pypi.org/test", "test")
            ledger = json.loads((root / "locks/download-ledger.json").read_text())
            self.assertEqual(ledger["received_bytes"], 10)
            self.assertFalse((root / "test").exists())

    def test_hash_corruption_is_accounted_but_not_persisted(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            acquisition = supply.Acquisition(root, 10)
            with patch.object(acquisition.opener, "open", return_value=Response(b"bad", 3)):
                with self.assertRaises(supply.SupplyError):
                    acquisition.fetch("https://pypi.org/test", "test", sha256=supply.digest(b"good"))
            self.assertEqual(acquisition.ledger["received_bytes"], 3)
            self.assertFalse((root / "test").exists())
            self.assertEqual(supply.Acquisition(root, 10).ledger["received_bytes"], 3)

    def test_archive_traversal_and_expansion_cap(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / "root"
            with patch.object(supply, "ROOT", root):
                with self.assertRaises(supply.SupplyError):
                    supply.write_bounded(root / "../outside.txt", b"escape")
                with patch.object(supply, "MAX_DISK", 2):
                    with self.assertRaises(supply.SupplyError):
                        supply.write_bounded(root / "notice", b"123")
            self.assertFalse((root.parent / "outside.txt").exists())


if __name__ == "__main__":
    unittest.main()
