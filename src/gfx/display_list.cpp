#include <algorithm>
#include <elt/gfx/display_list.hpp>
#include <type_traits>
#include <utility>

namespace elt::gfx {

    display_list::display_list(const display_list &other) : _open_clips(other._open_clips) {
        _commands.reserve(other._commands.size() + other._open_clips);
        _commands.assign(other._commands.begin(), other._commands.end());
    }

    display_list &display_list::operator=(const display_list &other) {
        if (this == &other)
            return *this;
        display_list copy(other);
        *this = std::move(copy);
        return *this;
    }

    display_list::display_list(display_list &&other) noexcept
        : _commands(std::move(other._commands)), _open_clips(std::exchange(other._open_clips, 0)) {}

    display_list &display_list::operator=(display_list &&other) noexcept {
        if (this == &other)
            return *this;
        _commands = std::move(other._commands);
        _open_clips = std::exchange(other._open_clips, 0);
        return *this;
    }

    void display_list::reserve_for(std::size_t extra) {
        const std::size_t needed = _commands.size() + extra + _open_clips;
        if (needed > _commands.capacity())
            _commands.reserve(std::max(needed, _commands.capacity() * 2));
    }

    void display_list::fill(elt::rect area, color pigment) {
        reserve_for(1);
        _commands.emplace_back(fill_cmd{area, pigment});
    }

    void display_list::fill_round_rect(elt::rect area, color pigment, int radius) {
        if (area.empty() || !pigment._alpha)
            return;
        if (radius <= 0) {
            fill(area, pigment);
            return;
        }
        reserve_for(1);
        _commands.emplace_back(fill_round_rect_cmd{area, pigment, radius});
    }

    void display_list::stroke_round_rect(elt::rect area, color pigment, int radius, int width) {
        if (area.empty() || !pigment._alpha || width <= 0)
            return;
        if (radius <= 0) {
            stroke_rect(area, pigment, width);
            return;
        }
        reserve_for(1);
        _commands.emplace_back(fill_round_rect_cmd{area, pigment, radius, width});
    }

    void display_list::fill_gradient(elt::rect area, const gradient &brush) {
        if (area.empty())
            return;
        reserve_for(1);
        _commands.emplace_back(gradient_cmd{area, brush});
    }

    void display_list::stroke_rect(elt::rect area, color pigment, int width) {
        reserve_for(1);
        _commands.emplace_back(stroke_rect_cmd{area, pigment, width});
    }

    void display_list::draw_line(elt::pt from, elt::pt to, color pigment, int width) {
        reserve_for(1);
        _commands.emplace_back(line_cmd{from, to, pigment, width});
    }

    void display_list::draw_text(elt::rect area, std::string_view text, color pigment, text_align align,
                                 font_desc font) {
        reserve_for(1);
        _commands.emplace_back(text_cmd{area, pigment, align, font, std::string(text)});
    }

    void display_list::outline(elt::rect area, std::span<const outline_point> points, color fg, color bg) {
        if (area.empty() || !fg._alpha || points.size() < 3 || points.size() > outline_max_points)
            return;
        reserve_for(1);
        _commands.emplace_back(outline_cmd{area, {points.begin(), points.end()}, fg, bg});
    }

    void display_list::push_clip(elt::rect area) {
        reserve_for(2);
        _commands.emplace_back(push_clip_cmd{area});
        ++_open_clips;
    }

    void display_list::pop_clip() noexcept {
        if (_open_clips == 0)
            return;
        --_open_clips;
        _commands.emplace_back(pop_clip_cmd{});
    }

    void display_list::replay(painter &target) const {
        for (const auto &cmd : _commands) {
            std::visit(
                [&target](const auto &entry) {
                    using cmd_t = std::decay_t<decltype(entry)>;
                    if constexpr (std::is_same_v<cmd_t, fill_cmd>) {
                        target.fill(entry._area, entry._color);
                    } else if constexpr (std::is_same_v<cmd_t, fill_round_rect_cmd>) {
                        if (entry._border)
                            target.stroke_round_rect(entry._area, entry._color, entry._radius, entry._border);
                        else
                            target.fill_round_rect(entry._area, entry._color, entry._radius);
                    } else if constexpr (std::is_same_v<cmd_t, gradient_cmd>) {
                        target.fill_gradient(entry._area, entry._brush);
                    } else if constexpr (std::is_same_v<cmd_t, stroke_rect_cmd>) {
                        target.stroke_rect(entry._area, entry._color, entry._width);
                    } else if constexpr (std::is_same_v<cmd_t, line_cmd>) {
                        target.draw_line(entry._from, entry._to, entry._color, entry._width);
                    } else if constexpr (std::is_same_v<cmd_t, text_cmd>) {
                        target.draw_text(entry._area, entry._text, entry._color, entry._align, entry._font);
                    } else if constexpr (std::is_same_v<cmd_t, outline_cmd>) {
                        target.outline(entry._area, entry._points, entry._fg, entry._bg);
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
