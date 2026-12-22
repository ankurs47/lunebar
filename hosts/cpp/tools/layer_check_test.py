#!/usr/bin/env python3
"""Tests for layer_check.py: what its allowlist lets through and what it stops."""

import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).parent))
import layer_check  # noqa: E402


class Violations(unittest.TestCase):
    def check(self, include: str, allowed=("lunebar/core/",), system=()):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "layer").mkdir()
            (root / "other").mkdir()
            (root / "layer" / "own.hpp").write_text("")
            (root / "other" / "foreign.hpp").write_text("")
            source = root / "layer" / "file.cpp"
            source.write_text(f"{include}\n")
            return layer_check.violations(source, allowed, system)

    def test_standard_headers_pass(self):
        self.assertEqual(self.check("#include <vector>"), [])

    def test_library_headers_fail_unless_allowed(self):
        self.assertTrue(self.check("#include <glib.h>"))
        self.assertEqual(self.check("#include <glib.h>", system=("glib",)), [])

    def test_allowed_prefixes_pass_and_others_fail(self):
        self.assertEqual(self.check('#include "lunebar/core/error.hpp"'), [])
        self.assertTrue(self.check('#include "lunebar/platform/x.hpp"'))

    def test_a_header_of_its_own_folder_passes(self):
        self.assertEqual(self.check('#include "own.hpp"'), [])

    def test_reaching_into_another_folder_fails(self):
        self.assertTrue(self.check('#include "../other/foreign.hpp"'))
        self.assertTrue(self.check('#include "layer/../other/foreign.hpp"'))


if __name__ == "__main__":
    unittest.main()
