// The async bridge (#90): Vala async methods as Promises, and calls that end with their owner.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import { abortable } from 'resource:///dev/lunebar/js/lunebar/abortable.js';
import { current_owner, Owner } from 'resource:///dev/lunebar/js/lunebar/owner.js';
import { promisify_namespace } from 'resource:///dev/lunebar/js/lunebar/promisify.js';
import { AbortError } from 'resource:///dev/lunebar/js/lunebar/task.js';
import { effect, state } from 'lunebar';
import { assert_eq, run, settle, test, wait } from './harness.js';

/** What a Vala async method looks like to GJS: `name(..., callback)` and `name_finish(result)`. */
class Thing {
    /** @param {number} x @param {(source: Thing, result: number) => void} callback */
    double(x, callback) {
        setTimeout(() => callback(this, x), 1);
    }

    /** @param {number} result */
    double_finish(result) {
        return result * 2;
    }

    /** @param {(source: null, result: string) => void} callback */
    static make(callback) {
        setTimeout(() => callback(null, 'made'), 1);
    }

    /** @param {string} result */
    static make_finish(result) {
        return result;
    }

    sync() {
        return 'sync';
    }
}

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return e;
    }
    return null;
}

test('async methods become Promises, and still take a callback', async () => {
    promisify_namespace({ Thing });
    assert_eq(await new Thing().double(21), 42);
    assert_eq(await Thing.make(), 'made');
    assert_eq(new Thing().sync(), 'sync', 'a method without _finish is left alone');
    const via_callback = await new Promise((resolve) =>
        new Thing().double(2, (source, result) => resolve(source.double_finish(result))),
    );
    assert_eq(via_callback, 4);
});

test('a call resolves with its result, given its owner’s cancellable', async () => {
    let given = null;
    const value = await abortable((cancellable) => {
        given = cancellable;
        return Promise.resolve('ok');
    });
    assert_eq(value, 'ok');
    assert_eq(given instanceof Gio.Cancellable, true);
});

test('disposing the owner rejects with AbortError at once and cancels the Vala side', async () => {
    const owner = new Owner(current_owner());
    const process = Gio.Subprocess.new(['sleep', '5'], Gio.SubprocessFlags.NONE);
    owner.on_cleanup(() => process.force_exit());
    Gio._promisify(Gio.Subprocess.prototype, 'wait_async');
    let cancellable = null;
    const call = abortable((c) => {
        cancellable = c;
        return process.wait_async(c);
    }, owner);
    const started = GLib.get_monotonic_time();
    owner.dispose();
    const error = await rejection(call);
    assert_eq(error instanceof AbortError, true, `AbortError (got ${error})`);
    assert_eq(cancellable.is_cancelled(), true, 'cancelled');
    assert_eq(GLib.get_monotonic_time() - started < 100000, true, 'at once');
});

test("GIO's cancellation becomes an AbortError; other errors pass through", async () => {
    const cancelled = new GLib.Error(Gio.IOErrorEnum, Gio.IOErrorEnum.CANCELLED, 'cancelled');
    assert_eq(
        (await rejection(abortable(() => Promise.reject(cancelled)))) instanceof AbortError,
        true,
    );
    const failed = new Error('bluetooth: pair: no reply');
    assert_eq(await rejection(abortable(() => Promise.reject(failed))), failed);
    const thrown = new Error('thrown');
    assert_eq(
        await rejection(
            abortable(() => {
                throw thrown;
            }),
        ),
        thrown,
    );
});

test('a disposed owner rejects without starting the call', async () => {
    const owner = new Owner(current_owner());
    owner.dispose();
    let started = false;
    const error = await rejection(
        abortable(() => {
            started = true;
            return Promise.resolve();
        }, owner),
    );
    assert_eq([error instanceof AbortError, started], [true, false]);
});

test("an effect's next run cancels the calls of the last one", async () => {
    const city = state('pune');
    const cancellables = [];
    effect(() => {
        city.get();
        abortable((c) => {
            cancellables.push(c);
            return new Promise(() => {});
        }).catch(() => {});
    });
    city.set('oslo');
    await settle();
    assert_eq(
        cancellables.map((c) => c.is_cancelled()),
        [true, false],
    );
});

test('calls after a yield are still owned by the run', async () => {
    const city = state('pune');
    const log = [];
    effect(function* () {
        const c = city.get();
        yield wait(1);
        try {
            yield abortable(() => new Promise(() => {}));
        } finally {
            log.push(`finally ${c}`);
        }
    });
    await wait(10);
    city.set('oslo');
    await settle();
    assert_eq(log, ['finally pune']);
});

await run();
