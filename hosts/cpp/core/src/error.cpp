#include "lunebar/core/error.hpp"

namespace lunebar::core {

Error current_exception_as_error() {
    try {
        throw;
    } catch (const Error& err) {
        return err;
    } catch (const std::exception& exc) {
        return Error::failed(exc.what());
    } catch (...) {
        return Error::failed("unknown C++ exception");
    }
}

} // namespace lunebar::core
