namespace Lunebar {
    // One connection's input as lines, and its output for text (api.md, "Processes, sockets and
    // files"): `bar.socket` and `bar.process` sit on it. Lines are split here, not in JS, and reach
    // JS in batches, one per read; `deliver` is where a filter would drop lines before JS sees
    // them.
    public class LineStream : Object {
        private const size_t CHUNK = 64 * 1024;

        // Complete lines without their line ends, in order, joined by `\n` (one string crosses to
        // JS more cheaply than an array, which a Vala signal can't carry to GJS anyway).
        public signal void lines (string text);

        // The input ended, once: `error` is null at end of file. Nothing is read after it.
        public signal void ended (string? error);

        protected Cancellable cancellable = new Cancellable ();
        private InputStream input;
        private OutputStream? output;
        private IOStream? connection;
        private ByteArray partial = new ByteArray ();
        private Queue<Bytes> writes = new Queue<Bytes> ();
        private bool writing;
        private bool finished;

        protected LineStream (InputStream input, OutputStream? output, IOStream? connection = null) {
            this.input = input;
            this.output = output;
            this.connection = connection;
        }

        // A connection to the Unix socket at `path`, reading at once.
        public static async LineStream open_socket (string path, Cancellable? cancellable = null) throws Error {
            var client = new SocketClient ();
            var connection = yield client.connect_async (new UnixSocketAddress (path), cancellable);
            var stream = new LineStream (connection.input_stream, connection.output_stream, connection);
            stream.start ();
            return stream;
        }

        // Starts reading; once.
        protected void start () {
            read_all.begin ();
        }

        // Queues `text` to be written as it is, after what was queued before.
        public void write (string text) {
            if (output == null || cancellable.is_cancelled ()) return;
            writes.push_tail (new Bytes (text.data));
            if (!writing) write_queued.begin ();
        }

        // Stops reading and writing, and closes the connection. `ended` is not emitted.
        public virtual void close () {
            finished = true;
            cancellable.cancel ();
            if (connection != null) connection.close_async.begin (Priority.DEFAULT, null);
        }

        private async void read_all () {
            try {
                while (true) {
                    var chunk = yield input.read_bytes_async (CHUNK, Priority.DEFAULT, cancellable);
                    if (chunk.length == 0) break;
                    deliver (split (chunk));
                }
                if (partial.len > 0) deliver ({ take_rest () });
                finish (null);
            } catch (Error e) {
                if (!(e is IOError.CANCELLED)) finish (e.message);
            }
        }

        // The complete lines in what was read so far plus `chunk`; the rest waits for more.
        private string[] split (Bytes chunk) {
            partial.append (chunk.get_data ());
            string[] complete = {};
            uint start = 0;
            for (uint i = 0; i < partial.len; i++) {
                if (partial.data[i] != '\n') continue;
                complete += line_at (start, i - start);
                start = i + 1;
            }
            partial.remove_range (0, start);
            return complete;
        }

        // The rest of the input, at its end.
        private string take_rest () {
            var line = line_at (0, partial.len);
            partial.set_size (0);
            return line;
        }

        // `length` bytes from `start` as a line: valid UTF-8, without a trailing `\r`.
        private string line_at (uint start, uint length) {
            if (length > 0 && partial.data[start + length - 1] == '\r') length--;
            var line = new StringBuilder.sized (length + 1);
            line.append_len ((string) (&partial.data[start]), length);
            return line.str.make_valid ((ssize_t) line.len);
        }

        private void deliver (string[] complete) {
            if (complete.length > 0 && !finished) lines (string.joinv ("\n", complete));
        }

        // Emits `ended` once, unless closed; a subclass may delay it.
        protected virtual void finish (string? error) {
            if (finished) return;
            finished = true;
            ended (error);
        }

        private async void write_queued () {
            writing = true;
            Bytes? next;
            while ((next = writes.pop_head ()) != null) {
                try {
                    yield output.write_all_async (next.get_data (), Priority.DEFAULT, cancellable, null);
                } catch (Error e) {
                    if (!(e is IOError.CANCELLED)) Log.core.failed (e, "can't write");
                    writes.clear ();
                }
            }
            writing = false;
        }
    }
}
