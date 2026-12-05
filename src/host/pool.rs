// The one thread pool for blocking or CPU-heavy work (architecture.md, "Thread pool"): a fixed set
// of workers fed by a channel. `run` resolves on the caller's main context, so the main thread
// never waits on a worker; `Send + 'static` keeps work away from what JS can see.
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{LazyLock, Mutex};
use std::thread;

use futures_channel::oneshot;

type Job = Box<dyn FnOnce() + Send>;

const MAX_THREADS: usize = 4;

static JOBS: LazyLock<Mutex<Sender<Job>>> = LazyLock::new(|| Mutex::new(start_workers()));

fn start_workers() -> Sender<Job> {
    let (sender, receiver) = channel::<Job>();
    let receiver = std::sync::Arc::new(Mutex::new(receiver));
    let count = thread::available_parallelism().map_or(1, |n| n.get()).min(MAX_THREADS);
    for i in 0..count {
        let receiver = receiver.clone();
        let spawned =
            thread::Builder::new().name(format!("lunebar-pool-{i}")).spawn(move || work(&receiver));
        if let Err(e) = spawned {
            log::warn!("can't start a pool thread: {e}");
        }
    }
    sender
}

// A worker: one job at a time, until the channel closes with the process. A job that panics fails
// its caller only (its result channel drops); the worker carries on.
fn work(receiver: &Mutex<Receiver<Job>>) {
    loop {
        let job = receiver.lock().unwrap_or_else(|e| e.into_inner()).recv();
        match job {
            Ok(job) => {
                let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(job));
            }
            Err(_) => return,
        }
    }
}

/// The work panicked; its panic was logged by the default hook.
#[derive(Debug, PartialEq, Eq)]
pub struct Panicked;

/// `work`'s result, computed on a pool thread.
pub async fn run<T: Send + 'static>(
    work: impl FnOnce() -> T + Send + 'static,
) -> Result<T, Panicked> {
    let (sender, receiver) = oneshot::channel();
    let job: Job = Box::new(move || {
        // The caller may have gone (cancelled); then the result is dropped.
        let _ = sender.send(work());
    });
    let sent = JOBS.lock().unwrap_or_else(|e| e.into_inner()).send(job);
    if sent.is_err() {
        return Err(Panicked);
    }
    receiver.await.map_err(|_| Panicked)
}

#[cfg(test)]
mod tests {
    use super::*;
    use gtk::glib;

    #[test]
    fn work_runs_off_the_calling_thread() {
        let caller = thread::current().id();
        let ctx = glib::MainContext::new();
        let worker = ctx.block_on(run(move || thread::current().id())).unwrap();
        assert_ne!(worker, caller);
    }

    #[test]
    fn panicking_jobs_fail_their_callers_and_the_workers_carry_on() {
        let ctx = glib::MainContext::new();
        // More panics than workers: a worker that died with its job would leave none.
        for _ in 0..=MAX_THREADS {
            assert_eq!(ctx.block_on(run(|| -> u8 { panic!("expected") })), Err(Panicked));
        }
        assert_eq!(ctx.block_on(run(|| 2 + 2)), Ok(4));
    }
}
