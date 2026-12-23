#pragma once

#include <string>

namespace elt::viewer {

    // Transient interaction state for the custom titlebar. Rendering and
    // command policy stay in the Viewer, while this object owns its lifecycle.
    struct titlebar_state {
            std::string _hot;
            bool _menu{}, _focus{}, _press{}, _swallow{};

            void reset() noexcept {
                _hot.clear();
                _menu = _focus = _press = _swallow = false;
            }

            void close_menu() noexcept {
                _menu = false;
            }

            void cancel_press() noexcept {
                _press = false;
                _swallow = false;
            }
    };

}  // namespace elt::viewer
