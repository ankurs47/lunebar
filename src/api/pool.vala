namespace Lunebar {
    // Work for the pool: it must not touch GObjects JS can see, and must not wait on other jobs.
    public delegate T PoolFunc<T> () throws Error;

    // The one thread pool for blocking or CPU-heavy work (architecture.md, "Thread pool"). Callers
    // resume on their own main context with the result or the error, so the main loop keeps running
    // while the work happens, and only the main thread touches what JS sees.
    [GIR (visible = false)]
    public class Pool {
        private static ThreadPool<PoolJob>? threads;

        // `work`'s result, computed on a pool thread. Cancelling resumes the caller at once with
        // IOError.CANCELLED; work already running can't be interrupted, and its result is dropped.
        public static async T run<T> (owned PoolFunc<T> work, Cancellable? cancellable = null) throws Error {
            if (cancellable != null) cancellable.set_error_if_cancelled ();
            var job = new Job<T> ((owned) work, MainContext.ref_thread_default ());
            job.resume = run.callback;
            ulong handler = 0;
            if (cancellable != null) handler = cancellable.connect (job.cancel);
            shared ().add (job);
            yield;
            if (handler != 0) cancellable.disconnect (handler);
            if (!job.completed) throw new IOError.CANCELLED ("cancelled");
            if (job.failure != null) throw job.failure.copy ();
            return job.result;
        }

        // Created on first use: CPU count threads, at most 4.
        private static unowned ThreadPool<PoolJob> shared () throws ThreadError {
            if (threads == null) {
                var size = int.min ((int) get_num_processors (), 4);
                threads = new ThreadPool<PoolJob>.with_owned_data ((job) => job.execute (), size, false);
            }
            return threads;
        }
    }

    private abstract class PoolJob {
        // On a pool thread.
        public abstract void execute ();
    }

    // One call of Pool.run: the worker fills in the outcome, then hands back to the caller's
    // context; `completed` and `resume` are only touched there.
    private class Job<T> : PoolJob {
        public T? result;
        public Error? failure;
        public bool completed;
        public SourceFunc? resume;

        private PoolFunc<T> work;
        private MainContext context;

        public Job (owned PoolFunc<T> work, MainContext context) {
            this.work = (owned) work;
            this.context = context;
        }

        public override void execute () {
            try {
                result = work ();
            } catch (Error e) {
                failure = (owned) e;
            }
            var idle = new IdleSource ();
            idle.set_callback (() => {
                completed = true;
                wake ();
                return Source.REMOVE;
            });
            idle.attach (context);
        }

        // From the cancellable's handler, which the resumed caller disconnects; disconnecting
        // inside the handler would wait for itself, so the caller resumes from an idle instead.
        public void cancel () {
            var idle = new IdleSource ();
            idle.set_callback (() => {
                wake ();
                return Source.REMOVE;
            });
            idle.attach (context);
        }

        // Resumes the caller, once: when the work completes, or earlier when it's cancelled.
        private void wake () {
            if (resume == null) return;
            var callback = (owned) resume;
            resume = null;
            callback ();
        }
    }
}
