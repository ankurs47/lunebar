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
        "batch": {
            "group": "io",
            "kind": "request",
            "args": [
                {"name": "body", "wire": "value", "ts": "unknown"},
                {"name": "items", "wire": "list", "ts": "unknown[]"},
            ],
            "result": "string",
        },
        "watch_demo": {
            "group": "io",
            "kind": "subscription",
            "args": [{"name": "path", "wire": "string", "ts": "string"}],
            "events": "DemoEvent",
        },
    },
}


class HostSchemaTests(unittest.TestCase):
    def test_render_emits_all_three_kinds_and_events(self) -> None:
        host.validate(SAMPLE)
        text = host.render(SAMPLE)
        self.assertIn("export interface Demo {", text)
        self.assertIn("export type DemoEvent = ['tick', number] | ['ended', null];", text)
        self.assertIn("ping(n: number): Demo;", text)
        self.assertIn("fetch: { args: [url: string]; result: string };", text)
        self.assertIn("watch_demo: { args: [path: string]; events: DemoEvent };", text)

    def test_render_cpp_models_and_bindings(self) -> None:
        models = host.render_cpp_models(SAMPLE)
        self.assertIn("struct Demo {", models)
        self.assertIn("double x{};", models)
        self.assertIn("to_value(const Demo& v)", models)
        self.assertIn("from_value(const Value& v, std::type_identity<Demo>", models)

        bindings = host.render_cpp_bindings(SAMPLE)
        self.assertIn("namespace core {", bindings)
        self.assertIn("virtual ::lunebar::contract::Value ping(std::uint32_t n) = 0;", bindings)
        self.assertIn(
            "virtual ::lunebar::core::Task<::lunebar::contract::Value> fetch(std::string url, std::stop_token stop) = 0;",
            bindings,
        )
        self.assertIn(
            "virtual std::unique_ptr<::lunebar::contract::Resource> watch_demo(std::string path, EventEmitter events) = 0;",
            bindings,
        )
        self.assertIn('reg.register_function("ping"', bindings)
        self.assertIn('reg.register_request("fetch"', bindings)
        self.assertIn('reg.register_subscription("watch_demo"', bindings)

    def test_request_arguments_are_owned_by_the_task(self) -> None:
        bindings = host.render_cpp_bindings(SAMPLE)
        self.assertIn(
            "batch(::lunebar::contract::Value body, ::lunebar::contract::ValueArray items, "
            "std::stop_token stop)",
            bindings,
        )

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
