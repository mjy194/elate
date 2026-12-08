#pragma once

#include <elt/core/geom.hpp>
#include <elt/core/input/key.hpp>
#include <variant>

namespace elt::ui::event::wnd {

    struct close_req {};  // The application calls wnd::close() to accept.

    struct closed {};  // Native window is gone.

    struct metrics_changed {};  // Query client_sz() and scale(); either may have changed.

    struct state_changed {};  // Query state() and caps(); either may have changed.

    struct focus {
            bool _focused{};
    };

    struct redraw {};  // Runtime is preparing a new frame; exposure can replay the previous one.

    enum class ptr_phase { down, move, up, cancel };
    enum class btn { none, left, middle, right };

    struct ptr {
            ptr_phase _phase{};
            elt::ptf _pos{};      // Logical client coordinates.
            btn _btn{btn::none};  // Changed button, not the full button state.
    };

    struct wheel {
            elt::ptf _pos{};  // Logical client coordinates.
            float _steps{};   // Positive toward the top; one step is one wheel detent.
    };

    struct key {
            core::input::key_event _input;
    };

}  // namespace elt::ui::event::wnd

namespace elt::ui {

    // Window notifications only. Control events are dispatched separately.
    using wnd_event =
        std::variant<event::wnd::close_req, event::wnd::closed, event::wnd::metrics_changed, event::wnd::state_changed,
                     event::wnd::focus, event::wnd::redraw, event::wnd::ptr, event::wnd::wheel, event::wnd::key>;

}  // namespace elt::ui
