"""Unit tests for contract/validate.py."""

import json
import pathlib
import tempfile
import unittest

import validate


def write_contract(root: pathlib.Path, version: str = "0.1.0") -> pathlib.Path:
    cdir = root / "contract"
    cdir.mkdir(parents=True)
    (cdir / "VERSION").write_text(f"{version}\n", encoding="utf-8")
    (cdir / "host.json").write_text(
        json.dumps(
            {
                "contract_version": version,
                "types": {},
                "events": {},
                "functions": {
                    "ping": {
                        "group": "core",
                        "kind": "function",
                        "args": [{"name": "n", "wire": "u32", "ts": "number"}],
                        "result": "void",
                    }
                },
            }
        ),
        encoding="utf-8",
    )
    (cdir / "services.json").write_text(
        json.dumps(
            {
                "contract_version": version,
                "types": {},
                "services": {
                    "demo": {
                        "type": "DemoService",
                        "fields": {"ok": {"type": "boolean"}},
                    }
                },
            }
        ),
        encoding="utf-8",
    )
    return cdir


class ContractValidateTests(unittest.TestCase):
    def test_accepts_consistent_contract_and_consumers(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            cdir = write_contract(root, "0.1.0")
            (root / "js").mkdir()
            (root / "js" / "CONTRACT_VERSION").write_text("0.1.0\n", encoding="utf-8")
            (root / "hosts" / "rust").mkdir(parents=True)
            (root / "hosts" / "rust" / "CONTRACT_VERSION").write_text("0.1.0\n", encoding="utf-8")
            self.assertEqual(validate.validate_dir(cdir, check_root=root), "0.1.0")

    def test_rejects_mismatched_schema_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            cdir = write_contract(root, "0.1.0")
            (cdir / "VERSION").write_text("0.2.0\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "contract_version"):
                validate.validate_dir(cdir)

    def test_rejects_mismatched_consumer_pin(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            cdir = write_contract(root, "0.2.0")
            (root / "js").mkdir()
            (root / "js" / "CONTRACT_VERSION").write_text("0.1.0\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "CONTRACT_VERSION"):
                validate.validate_dir(cdir, check_root=root)

    def test_rejects_non_semver_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            cdir = write_contract(root, "v0.1.0")
            with self.assertRaisesRegex(ValueError, "SemVer"):
                validate.validate_dir(cdir)

    def test_cli_contract_dir_defaults_to_standalone_without_consumers(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            cdir = write_contract(root, "0.1.0")
            self.assertEqual(validate.main(["--contract-dir", str(cdir)]), 0)
            self.assertEqual(
                validate.main(["--contract-dir", str(cdir), "--check-root", str(root)]), 1
            )

    def test_real_repository_contract_is_valid(self) -> None:
        cdir = pathlib.Path(__file__).resolve().parent
        self.assertEqual(validate.validate_dir(cdir, check_root=cdir.parent), "0.1.0")


if __name__ == "__main__":
    unittest.main()
