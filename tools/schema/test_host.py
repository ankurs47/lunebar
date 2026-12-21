"""Unit tests for tools/schema/host.py."""

import unittest

import host


SAMPLE = {
    "types": {
        "HandleId": {"type": "number"},
        "Token": {"type": "number"},
        "CallbackId": {"type": "number"},
        "Failure": {"fields": {"name": {"type": "string"}, "message": {"type": "string"}, "reason": {"type": "string"}}},
        "Demo": {"doc": "A demo struct.", "fields": {"x": {"type": "number"}}},
    },
    "events": {
        "DemoEvent": {"variants": [["tick", "number"], ["ended", "null"]]},
    },
    "functions": {
        "set_dispatch": {
            "group": "engine",
            "kind": "function",
            "args": [{"name": "dispatch", "ts": "(id: CallbackId, kind: string, payload: unknown) => void"}],
            "result": "void",
        },
        "ping": {
            "group": "core",
            "kind": "function",
            "args": [{"name": "n", "wire": "u32", "ts": "number"}],
            "result": "Demo",
        },
        "fetch": {
            "group": "io",
            "kind": "request",
            "args": [{"name": "url", "wire": "string", "ts": "string"}],
            "result": "string",
        },
        "connect_demo": {
            "group": "io",
            "kind": "opening",
            "args": [{"name": "path", "wire": "string", "ts": "string"}],
            "events": "DemoEvent",
        },
        "watch_demo": {
            "group": "io",
            "kind": "subscription",
            "args": [],
            "events": [["changed", "null"]],
        },
    },
}


class HostSchemaTests(unittest.TestCase):
    def test_render_emits_all_four_kinds_and_events(self) -> None:
        host.validate(SAMPLE)
        text = host.render(SAMPLE)
        self.assertIn("export interface Demo {", text)
        self.assertIn("export type DemoEvent = ['tick', number] | ['ended', null];", text)
        self.assertIn("ping(n: number): Demo;", text)
        self.assertIn("fetch: { args: [url: string]; result: string };", text)
        self.assertIn("connect_demo: { args: [path: string]; events: DemoEvent };", text)
        self.assertIn("watch_demo: { args: []; events: ['changed', null] };", text)

    def test_validate_rejects_unknown_wire_arg_type(self) -> None:
        bad = {
            "types": {},
            "events": {},
            "functions": {
                "oops": {
                    "group": "core",
                    "kind": "function",
                    "args": [{"name": "x", "wire": "bogus", "ts": "number"}],
                    "result": "void",
                }
            },
        }
        with self.assertRaises(ValueError):
            host.validate(bad)


if __name__ == "__main__":
    unittest.main()
