#include "runtime.hpp"

#include "lunebar/core/error.hpp"

namespace lunebar::engine {

Runtime::Runtime() : runtime_(JS_NewRuntime()) {
    if (runtime_ == nullptr) {
        throw core::Error::failed("the JS engine could not create a runtime");
    }
    context_ = JS_NewContext(runtime_);
    if (context_ == nullptr) {
        JS_FreeRuntime(runtime_);
        throw core::Error::failed("the JS engine could not create a context");
    }
}

Runtime::~Runtime() {
    JS_FreeContext(context_);
    JS_FreeRuntime(runtime_);
}

} // namespace lunebar::engine
