namespace Lunebar {
    public errordomain PickError {
        // The program isn't valid jq.
        COMPILE,
        // The payload isn't JSON.
        PARSE,
        // The program failed on the payload (`error`, a type error, `halt_error`).
        RUN,
        // The program produced no output, or more than one.
        OUTPUT
    }

    // `pick`: a jq program that reduces a large JSON payload off the main thread, so only the small
    // result reaches JS (api.md, "Reducing large results"). I/O classes call `apply` inside their
    // own pool job; `reduce` is the same as a pool job of its own.
    public class Pick {
        private static Programs? cache;

        // `json` reduced by `program`, serialized as JSON; on the pool, then back on this context.
        public static async string reduce (string program, Bytes json, Cancellable? cancellable = null)
        throws Error {
            return yield Pool.run<string> (() => apply (program, json.get_data ()), cancellable);
        }

        // The same, on the calling thread; for code already on a pool thread.
        [GIR (visible = false)]
        public static string apply (string program, uint8[] json) throws PickError {
            var lender = programs ();
            var compiled = lender.take (program);
            try {
                return compiled.run (json);
            } finally {
                lender.give (program, compiled);
            }
        }

        // Frees the compiled programs no job holds, at shutdown; leak checkers can't see that the
        // cache still owns them, since jq keeps its stack by a pointer to the block's end.
        [GIR (visible = false)]
        public static void release () {
            lock (cache) {
                cache = null;
            }
        }

        private static Programs programs () {
            lock (cache) {
                if (cache == null) cache = new Programs ();
            }
            return cache;
        }
    }

    // Compiled programs by text, each lent to one job at a time: a jq_state is never shared
    // between threads, and compiling (jq's builtins included) happens once per concurrent use.
    private class Programs {
        private Mutex mutex = Mutex ();
        private HashTable<string, GenericArray<JqProgram>> idle =
            new HashTable<string, GenericArray<JqProgram>> (str_hash, str_equal);

        public JqProgram take (string program) throws PickError {
            mutex.lock ();
            var free = idle[program];
            JqProgram? compiled = free != null && free.length > 0 ? free.steal_index_fast (free.length - 1) : null;
            mutex.unlock ();
            return compiled ?? new JqProgram (program);
        }

        public void give (string program, JqProgram compiled) {
            mutex.lock ();
            var free = idle[program];
            if (free == null) {
                free = new GenericArray<JqProgram> ();
                idle[program] = free;
            }
            free.add (compiled);
            mutex.unlock ();
        }
    }
}
