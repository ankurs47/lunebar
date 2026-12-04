namespace Lunebar {
    // A weak reference a deferred callback can capture, so the callback doesn't keep its target
    // alive (a WeakRef is a struct, which closures don't capture).
    internal class WeakTarget {
        private WeakRef @ref;

        public WeakTarget (Object target) {
            @ref = WeakRef (target);
        }

        public Object? get () {
            return @ref.get ();
        }
    }
}
