#pragma once

#include <elt/build/bundle.hpp>
#include <string_view>

namespace elt::compiler {
    // Parse and compile without executing user code. The module resolver only sees graph contents.
    void check_script(std::string_view source);
    void check_modules(const build::mod_graph &graph);
}  // namespace elt::compiler
