#pragma once

#include <elt/core/geom.hpp>
#include <elt/ui/event/wnd.hpp>
#include <functional>

namespace elt::ui {

    enum class wnd_mode { top_level, owned, embedded };

    enum class wnd_state { normal, minimized, maximized };

    enum class wnd_decor { system, custom, none };
    enum class wnd_hit { client, drag, left, right, top, bottom, top_left, top_right, bottom_left, bottom_right };

    struct wnd_caps {
            bool _minimize{};
            bool _maximize{};
            bool _move{};
            bool _resize{};
            bool operator==(const wnd_caps &) const = default;
    };

    struct wnd_hooks {
            std::function<void(const wnd_event &)> _on_event;
            std::function<wnd_hit(elt::ptf)>
                _hit_test;  // Logical client coordinates; synchronous, no window mutations.
    };

}  // namespace elt::ui
