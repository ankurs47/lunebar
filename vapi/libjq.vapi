// The parts of libjq Lunebar uses: compile a program, parse JSON, run, serialize (api.md, "Reducing
// large results"). Every jv function consumes its jv arguments unless noted, and so do jq_start and
// the error callback's caller; jv_copy adds a reference. Vala sees jv as a plain value and never
// copies or frees it itself.
[CCode (cheader_filename = "jq.h,jv.h")]
namespace Jq {
    [CCode (cname = "jv_kind", cprefix = "JV_KIND_", has_type_id = false)]
    public enum Kind {
        INVALID,
        NULL,
        FALSE,
        TRUE,
        NUMBER,
        STRING,
        ARRAY,
        OBJECT
    }

    // A reference-counted JSON value, passed by value; freed by hand with free ().
    [SimpleType]
    [CCode (cname = "jv", has_type_id = false, destroy_function = "")]
    public struct Value {
        [CCode (cname = "jv_parse_sized")]
        public static Value parse (char* text, int length);
        [CCode (cname = "jv_copy")]
        public Value copy ();
        [CCode (cname = "jv_free")]
        public void free ();
        // Doesn't consume.
        [CCode (cname = "jv_get_kind")]
        public Kind kind ();
        [CCode (cname = "jv_invalid_has_msg")]
        public bool has_message ();
        [CCode (cname = "jv_invalid_get_msg")]
        public Value message ();
        [CCode (cname = "jv_dump_string")]
        public Value dump (int flags = 0);
        // Doesn't consume; valid while the value is.
        [CCode (cname = "jv_string_value")]
        public unowned string string_value ();
    }

    [CCode (cname = "jq_msg_cb", has_target = true, instance_pos = 0)]
    public delegate void MessageFunc (Value message);

    // One compiled program and its interpreter; used by one thread at a time.
    [Compact]
    [CCode (cname = "jq_state", free_function = "jq_teardown", free_function_address_of = true)]
    public class State {
        [CCode (cname = "jq_init")]
        public State ();
        [CCode (cname = "jq_set_error_cb")]
        public void set_error_func (MessageFunc? func);
        [CCode (cname = "jq_compile")]
        public bool compile (string program);
        [CCode (cname = "jq_start")]
        public void start (Value input, int flags = 0);
        [CCode (cname = "jq_next")]
        public Value next ();
        [CCode (cname = "jq_halted")]
        public bool halted ();
        [CCode (cname = "jq_get_error_message")]
        public Value error_message ();
    }
}
