#pragma once

#include <elt/runtime/wnd_tasks.hpp>

namespace elt::ui {
    class wnd;
}

namespace elt::runtime {
    // Deprecated spelling kept for source compatibility; new code uses wnd_tasks and elt::app.
    using desktop_hooks [[deprecated("use elt::runtime::wnd_tasks")]] = wnd_tasks;

    // Compatibility entry point for a standalone window. Use elt::app for multiple windows.
    int run_desktop(ui::wnd &, const desktop_hooks & = {});

}  // namespace elt::runtime
