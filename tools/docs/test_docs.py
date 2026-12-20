"""Tests for the docs generators: what they render and the errors they stop at.

Run: python3 -m unittest discover -s tools/docs -q   (the docs-tools-tests pre-commit hook)
"""

import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).parent))
import examples  # noqa: E402
import reference  # noqa: E402


class TypeText(unittest.TestCase):
    def test_unions_arrays_and_literals_print_as_typescript(self):
        top = {"type": "literal", "value": "top"}
        union = {"type": "union", "types": [top, {"type": "intrinsic", "name": "null"}]}
        self.assertEqual(reference.type_text(union), "'top' | null")
        array = {"type": "array", "elementType": union}
        self.assertEqual(reference.type_text(array), "('top' | null)[]")

    def test_an_object_type_is_spelled_out_only_one_level_deep(self):
        number = {"type": "intrinsic", "name": "number"}
        inner = {"type": "reflection", "declaration": {"children": [{"name": "a", "type": number}]}}
        outer = {"type": "reflection", "declaration": {"children": [{"name": "o", "type": inner}]}}
        self.assertEqual(reference.type_text(outer), "{ o: { a: number } }")
        deeper = {"type": "reflection", "declaration": {"children": [{"name": "d", "type": outer}]}}
        self.assertEqual(reference.type_text(deeper), "{ d: { o: { ... } } }")


class Descriptions(unittest.TestCase):
    def test_an_export_without_a_description_is_listed_by_its_full_name(self):
        summary = {"summary": [{"text": "x"}]}
        said = {"kind": reference.FUNCTION, "name": "a", "signatures": [{"comment": summary}]}
        silent = {"kind": reference.VARIABLE, "name": "b"}
        space = {"kind": reference.NAMESPACE, "name": "http", "children": [silent]}
        reexport = {"kind": reference.REFERENCE, "name": "c"}
        self.assertEqual(reference.undescribed([said, silent, space, reexport]), ["b", "http.b"])


class Links(unittest.TestCase):
    def test_a_link_with_a_label_or_a_member_links_to_its_entry(self):
        reference.ANCHORED.update({"state", "bar.history"})
        self.assertIn('href="#state"', reference.link_html("state the signal"))
        self.assertIn('href="#bar-history"', reference.link_html("bar.history | history"))
        self.assertNotIn("href", reference.link_html("nothing"))


class Examples(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.dir.name)
        (self.root / "tools/docs/shots/examples").mkdir(parents=True)
        (self.root / "docs/shots").mkdir(parents=True)

    def tearDown(self):
        self.dir.cleanup()

    def add(self, name, source, pictures=True):
        (self.root / f"tools/docs/shots/examples/{name}.js").write_text(source)
        for scheme in ("light", "dark") if pictures else ():
            (self.root / f"docs/shots/{name}-{scheme}.png").write_bytes(b"")

    def test_an_example_without_a_header_is_refused(self):
        self.add("a", "import { w } from 'lunebar';\n")
        self.assertIn("first line", examples.problem("a", self.root))

    def test_an_example_without_pictures_is_refused(self):
        self.add("a", "// shot: bar\nexport default 1;\n", pictures=False)
        self.assertIn("no screenshot", examples.problem("a", self.root))

    def test_a_missing_example_is_refused(self):
        self.assertEqual(examples.problem("nope", self.root), "no example nope")

    def test_unphotographed_code_needs_no_pictures_and_shows_none(self):
        self.add("a", "// shot: none\nexport default 1;\n", pictures=False)
        self.assertIsNone(examples.problem("a", self.root))
        self.assertNotIn("<picture>", examples.figure("a", "alt", self.root))

    def test_a_marker_that_does_not_parse_is_an_error(self):
        self.add("a", "// shot: bar\nexport default 1;\n")
        page = self.root / "docs/p.html"
        page.write_text('<!-- example: a "say "hi"" -->\n<!-- /example -->\n')
        self.assertEqual(examples.main(self.root), 1)

    def test_the_figure_shows_the_source_without_its_header_and_both_pictures(self):
        self.add("a", "// shot: panel\n\nexport default '<&>';\n")
        self.assertIsNone(examples.problem("a", self.root))
        figure = examples.figure("a", "alt", self.root)
        self.assertIn("export default '&lt;&amp;&gt;';", figure)
        self.assertNotIn("shot:", figure)
        self.assertIn("shots/a-dark.png", figure)
        self.assertIn("shots/a-light.png", figure)


if __name__ == "__main__":
    unittest.main()
