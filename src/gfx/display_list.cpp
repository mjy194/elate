#include <elt/gfx/display_list.hpp>

namespace elt::gfx {

    void display_list::fill(fund::rect area, color color) {
        _commands.emplace_back(fill_cmd{area, color});
    }

    void display_list::text_centered(fund::rect area, std::string_view text, color color) {
        _commands.emplace_back(text_cmd{area, color, std::string(text)});
    }

    void display_list::replay(painter &target) const {
        for (const auto &command : _commands) {
            if (const auto *fill = std::get_if<fill_cmd>(&command)) {
                target.fill(fill->_area, fill->_color);
            } else {
                const auto &text = std::get<text_cmd>(command);
                target.text_centered(text._area, text._text, text._color);
            }
        }
    }

}  // namespace elt::gfx
