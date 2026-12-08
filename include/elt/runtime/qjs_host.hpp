#pragma once

#include <elt/runtime/react_host.hpp>

namespace elt::runtime {
    // Compatibility with the old public spelling; rebuild against the new library.
    using qjs_host = react_host;
}  // namespace elt::runtime
