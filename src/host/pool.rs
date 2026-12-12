// The one thread pool for blocking or CPU-heavy work (architecture.md, "Thread pool"): a fixed set
// of workers fed by a channel. `run` resolves on the caller's main context, so the main thread
// never waits on a worker; `Send + 'static` keeps work away from what JS can see.
use std::io;
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, LazyLock, Mutex};
use std::thread;

use futures_channel::oneshot;

type Job = Box<dyn FnOnce() + Send>;

const MAX_THREADS: usize = 4;

static JOBS: LazyLock<Mutex<Option<Sender<Job>>>> = LazyLock::new(|| Mutex::new(start_workers()));

// None when no worker started: `run` then fails at once instead of awaiting a job no one takes.
fn start_workers() -> Option<Sender<Job>> {
    start_workers_with(spawn_worker)
}

// The seam the all-spawns-fail test uses; production always passes `spawn_worker`.
fn start_workers_with(
    spawn: impl Fn(usize, &Arc<Mutex<Receiver<Job>>>) -> io::Result<()>,
) -> Option<Sender<Job>> {
    let (sender, receiver) = channel::<Job>();
    let receiver = Arc::new(Mutex::new(receiver));
    let count = thread::available_parallelism().map_or(1, |n| n.get()).min(MAX_THREADS);
    let mut started = 0;
    for i in 0..count {
        match spawn(i, &receiver) {
            Ok(()) => started += 1,
            Err(e) => log::warn!("can't start a pool thread: {e}"),
        }
    }
    if started == 0 {
        log::error!("no pool thread could start; blocking work will fail");
        return None;
    }
    Some(sender)
}

fn spawn_worker(i: usize, receiver: &Arc<Mutex<Receiver<Job>>>) -> io::Result<()> {
    let receiver = receiver.clone();
    thread::Builder::new()
        .name(format!("lunebar-pool-{i}"))
        .spawn(move || work(&receiver))
        .map(|_| ())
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

/// Why the work has no result: it panicked, or no worker could run it.
#[derive(Debug, PartialEq, Eq)]
pub enum Failed {
    /// The work panicked; its panic was logged by the default hook.
    Panicked,
    /// No pool thread could be started, so the work never ran.
    NoWorker,
}

impl std::fmt::Display for Failed {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Panicked => write!(f, "panicked"),
            Self::NoWorker => write!(f, "no worker thread could start"),
        }
    }
}

/// `work`'s result, computed on a pool thread.
pub async fn run<T: Send + 'static>(
    work: impl FnOnce() -> T + Send + 'static,
) -> Result<T, Failed> {
    let (sender, receiver) = oneshot::channel();
    let job: Job = Box::new(move || {
        // The caller may have gone (cancelled); then the result is dropped.
        let _ = sender.send(work());
    });
    submit(&JOBS, job)?;
    receiver.await.map_err(|_| Failed::Panicked)
}

// Hands `job` to a worker; `NoWorker` when none started, so nothing would ever run it.
fn submit(queue: &Mutex<Option<Sender<Job>>>, job: Job) -> Result<(), Failed> {
    let queue = queue.lock().unwrap_or_else(|e| e.into_inner());
    let sender = queue.as_ref().ok_or(Failed::NoWorker)?;
    sender.send(job).map_err(|_| Failed::NoWorker)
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
            assert_eq!(ctx.block_on(run(|| -> u8 { panic!("expected") })), Err(Failed::Panicked));
        }
        assert_eq!(ctx.block_on(run(|| 2 + 2)), Ok(4));
    }

    #[test]
    fn a_pool_that_started_no_worker_fails_instead_of_hanging() {
        let no_workers = Mutex::new(None);
        assert_eq!(submit(&no_workers, Box::new(|| {})), Err(Failed::NoWorker));
    }

    #[test]
    fn a_pool_whose_workers_all_fail_to_start_has_no_sender() {
        let pool = start_workers_with(|_, _| Err(io::Error::other("no thread")));
        assert!(pool.is_none());
    }
}
