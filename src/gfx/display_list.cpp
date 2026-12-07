#include <elt/gfx/display_list.hpp>
#include <type_traits>

namespace elt::gfx {

    void display_list::fill(elt::rect area, color pigment) {
        _commands.emplace_back(fill_cmd{area, pigment});
    }

    void display_list::stroke_rect(elt::rect area, color pigment, int width) {
        _commands.emplace_back(stroke_rect_cmd{area, pigment, width});
    }

    void display_list::draw_line(elt::pt from, elt::pt to, color pigment, int width) {
        _commands.emplace_back(line_cmd{from, to, pigment, width});
    }

    void display_list::draw_text(elt::rect area, std::string_view text, color pigment, text_align align) {
        _commands.emplace_back(text_cmd{area, pigment, align, std::string(text)});
    }

    void display_list::push_clip(elt::rect area) {
        _commands.emplace_back(push_clip_cmd{area});
    }

    void display_list::pop_clip() {
        _commands.emplace_back(pop_clip_cmd{});
    }

    void display_list::replay(painter &target) const {
        for (const auto &cmd : _commands) {
            std::visit(
                [&target](const auto &entry) {
                    using cmd_t = std::decay_t<decltype(entry)>;
                    if constexpr (std::is_same_v<cmd_t, fill_cmd>) {
                        target.fill(entry._area, entry._color);
                    } else if constexpr (std::is_same_v<cmd_t, stroke_rect_cmd>) {
                        target.stroke_rect(entry._area, entry._color, entry._width);
                    } else if constexpr (std::is_same_v<cmd_t, line_cmd>) {
                        target.draw_line(entry._from, entry._to, entry._color, entry._width);
                    } else if constexpr (std::is_same_v<cmd_t, text_cmd>) {
                        target.draw_text(entry._area, entry._text, entry._color, entry._align);
                    } else if constexpr (std::is_same_v<cmd_t, push_clip_cmd>) {
                        target.push_clip(entry._area);
                    } else if constexpr (std::is_same_v<cmd_t, pop_clip_cmd>) {
                        target.pop_clip();
                    }
                },
                cmd);
        }
    }

}  // namespace elt::gfx
