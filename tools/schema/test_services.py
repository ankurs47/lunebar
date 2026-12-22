"""Unit tests for tools/schema/services.py."""

import unittest

import services


SAMPLE = {
    "types": {
        "SampleKind": {"type": "'a' | 'b'"},
        "SampleSub": {"fields": {"k": {"type": "string"}}},
    },
    "services": {
        "demo": {
            "type": "DemoService",
            "records": {
                "DemoStats": {"fields": {"total": {"type": "number | null"}}},
            },
            "items": {
                "DemoItem": {
                    "fields": {
                        "id": {"type": "string"},
                        "level": {"type": "number", "writable": True},
                        "note": {"type": "string", "optional": True},
                    },
                    "methods": {
                        "pick": {"call": "pick_item"},
                        "join": {
                            "call": "join_item",
                            "async": True,
                            "params": "opts?: { key?: string }",
                            "options": {"api": "demo.join", "strings": ["key"]},
                        },
                    },
                },
            },
            "fields": {
                "name": {"kind": "constant", "type": "string"},
                "stats": {"kind": "record", "record": "DemoStats", "feed": "a"},
                "items": {"kind": "list", "item": "DemoItem", "feed": "a"},
                "current": {"kind": "item", "list": "items", "feed": "a"},
                "level": {"type": "number", "feed": "b", "writable": True},
            },
            "methods": {
                "reset": {},
                "scan": {"async": True, "returns": "boolean"},
            },
            "holds": {"live": "keeps polling fast"},
        },
    },
}


class ServicesSchemaTests(unittest.TestCase):
    def test_build_table_extracts_fields_methods_writes_and_options(self) -> None:
        table = services.build_table(SAMPLE["services"]["demo"])
        self.assertEqual([f["name"] for f in table["fields"]], ["name", "stats", "items", "current", "level"])
        self.assertEqual(table["fields"][3], {"name": "current", "kind": "item", "list": "items", "feed": "a", "writable": False})
        self.assertEqual(table["methods"], ["reset"])
        self.assertEqual(table["async_methods"], ["scan"])
        self.assertEqual(table["item_methods"], [{"list": "items", "name": "pick", "method": "pick_item"}])
        self.assertEqual(table["async_item_methods"], [{"list": "items", "name": "join", "method": "join_item"}])
        self.assertEqual(table["item_writes"], [{"list": "items", "name": "level"}])
        self.assertEqual(table["holds"], ["live"])
        self.assertEqual(table["method_options"], [{"method": "join_item", "api": "demo.join", "strings": ["key"]}])

    def test_render_types_emits_signals_writable_and_methods(self) -> None:
        text = services.render_types(SAMPLE)
        self.assertIn("export type SampleKind = 'a' | 'b';", text)
        self.assertIn("export interface DemoStats {\n    total: Signal<number | null>;\n}", text)
        self.assertIn("id: string;", text)
        self.assertIn("level: Writable<number>;", text)
        self.assertIn("note?: Signal<string>;", text)
        self.assertIn("join: (opts?: { key?: string }) => Promise<void>;", text)
        self.assertIn("current: Signal<DemoItem | null>;", text)
        self.assertIn("scan: () => Promise<boolean>;", text)
        self.assertIn("hold: (intent: 'live') => void;", text)
        self.assertIn("export interface BuiltinServices {\n    demo: DemoService;\n}", text)

    def test_render_cpp_tables_emits_enums_structs_and_metadata(self) -> None:
        text = services.render_cpp_tables(SAMPLE)
        self.assertIn("enum class SampleKind : std::uint8_t {", text)
        self.assertIn("struct SampleSub {", text)
        self.assertIn("struct DemoItem {", text)
        self.assertIn("std::optional<std::string> note;", text)
        self.assertIn("inline constexpr ServiceTable kDemo =", text)
        self.assertIn("kAll = {&kDemo};", text)

    def test_validate_rejects_unknown_list_target(self) -> None:
        broken = {
            "services": {
                "bad": {
                    "type": "BadService",
                    "fields": {"x": {"kind": "item", "list": "missing"}},
                }
            }
        }
        with self.assertRaises(ValueError):
            services.validate(broken)


if __name__ == "__main__":
    unittest.main()
