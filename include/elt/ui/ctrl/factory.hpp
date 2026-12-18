#pragma once

#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/ctrl.hpp>

namespace elt::ui {

    std::unique_ptr<ctrl> make_ctrl(core::node_kind kind);
    void register_builtin_ctrls(core::type_registry &registry);

}  // namespace elt::ui
