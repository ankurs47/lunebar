// The C side of module_hook.cpp, for Vala (runtime.vala binds it).
#pragma once

#include <gjs/gjs.h>

G_BEGIN_DECLS

// Called with the URI of the module each import resolves to: once per import, so a module
// imported twice comes twice.
// NOLINTNEXTLINE(modernize-use-using): a C header, where `using` doesn't exist.
typedef void (*LunebarModuleResolved) (const char *uri, void *user_data);

// Reports every module `context` resolves to `resolved`, from now until the context is freed. One
// context at a time, as GJS allows.
void lunebar_module_hook_install (GjsContext *context, LunebarModuleResolved resolved,
                                  void *user_data);

G_END_DECLS
