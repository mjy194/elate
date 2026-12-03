#pragma once

#include <elt/ui/wnd.hpp>

namespace elt {

    using wnd = ui::wnd;

    // Drive the window on its UI thread until it closes. The caller owns it.
    int run(wnd &);

}  // namespace elt
