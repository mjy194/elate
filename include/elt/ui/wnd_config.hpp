#pragma once
#include <string>

namespace elt::ui {

    enum class wnd_decor { system, custom, none };
    enum class wnd_action { close, minimize, maximize_restore };
    enum class wnd_hit { client, drag, left, right, top, bottom, top_left, top_right, bottom_left, bottom_right };

    struct wnd_config {
            std::string _title;
            wnd_decor _decorations = wnd_decor::custom;
            bool operator==(const wnd_config &) const = default;
    };
}  // namespace elt::ui
