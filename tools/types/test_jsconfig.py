"""Checks that data/init/jsconfig.json matches tools/types/jsconfig.json compilerOptions."""

import json
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def compiler_options(path: pathlib.Path) -> dict:
    data = json.loads(path.read_text(encoding="utf-8"))
    opts = dict(data["compilerOptions"])
    opts.pop("paths", None)
    return opts


class JsConfigParityTests(unittest.TestCase):
    def test_starter_jsconfig_matches_repo_config_checks(self) -> None:
        starter = ROOT / "data" / "init" / "jsconfig.json"
        repo = ROOT / "tools" / "types" / "jsconfig.json"
        self.assertEqual(compiler_options(starter), compiler_options(repo))


if __name__ == "__main__":
    unittest.main()
