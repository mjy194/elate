#pragma once

#include <elt/build/bundle.hpp>

namespace elt::compiler {
    build::bundle_result link(const build::mod_graph &graph);
}  // namespace elt::compiler
