#pragma once

#include <elt/core/uitree.hpp>

namespace elt::ui {

    std::unique_ptr<core::ctrl> make_ctrl(core::node_kind kind);

}  // namespace elt::ui
