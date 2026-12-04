// Chains GJS's module resolve hook so Lunebar learns which files the config loaded, for restart
// on change (#28). GJS keeps its module registry out of reach; SpiderMonkey calls this hook for
// every static import, and again when each dynamic import finishes. C++ because SpiderMonkey's
// API is.
#include "module_hook.h"

#include <js/CharacterEncoding.h>
#include <js/Modules.h>
#include <js/PropertyAndElement.h>
#include <jsapi.h>

namespace {

// GJS's own hook: the same function for every context, so one copy serves them all.
JS::ModuleResolveHook gjs_resolve;
LunebarModuleResolved on_resolved;
void *on_resolved_data;

// The `uri` GJS's loader keeps in each module's private value (`{ id, uri, internal }`).
JS::UniqueChars module_uri (JSContext *cx, JS::HandleObject module) {
    JS::RootedValue priv (cx, JS::GetModulePrivate (module));
    if (!priv.isObject ()) return nullptr;
    JS::RootedObject object (cx, &priv.toObject ());
    JSAutoRealm realm (cx, object);
    JS::RootedValue uri (cx);
    if (!JS_GetProperty (cx, object, "uri", &uri)) {
        JS_ClearPendingException (cx);
        return nullptr;
    }
    if (!uri.isString ()) return nullptr;
    JS::RootedString text (cx, uri.toString ());
    return JS_EncodeStringToUTF8 (cx, text);
}

JSObject *resolve (JSContext *cx, JS::HandleValue referencing, JS::HandleObject request) {
    JS::RootedObject module (cx, gjs_resolve (cx, referencing, request));
    if (module && on_resolved) {
        if (JS::UniqueChars uri = module_uri (cx, module))
            on_resolved (uri.get (), on_resolved_data);
    }
    return module;
}

} // namespace

extern "C" void lunebar_module_hook_install (GjsContext *context, LunebarModuleResolved resolved,
                                             void *user_data) {
    auto *cx = static_cast<JSContext *> (gjs_context_get_native_context (context));
    JSRuntime *rt = JS_GetRuntime (cx);
    JS::ModuleResolveHook current = JS::GetModuleResolveHook (rt);
    if (current != resolve) gjs_resolve = current;
    on_resolved = resolved;
    on_resolved_data = user_data;
    JS::SetModuleResolveHook (rt, resolve);
}
