#pragma once

#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/ctrl.hpp>

namespace elt::ui {

    enum class ctrl_kind { view, text, button, column, row, grid, slider, icon, gradient_field, icon_button, stack };

    std::unique_ptr<ctrl> make_ctrl(ctrl_kind kind);
    void register_builtin_ctrls(core::type_registry &registry);

}  // namespace elt::ui
