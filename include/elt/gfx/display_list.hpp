#pragma once

#include <cstddef>
#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <string>
#include <variant>
#include <vector>

namespace elt::gfx {

    // A window frame's drawing commands, not an image or a per-control cache.
    class display_list final : public painter {
        public:
            display_list() = default;
            display_list(const display_list &);
            display_list &operator=(const display_list &);
            display_list(display_list &&) noexcept;
            display_list &operator=(display_list &&) noexcept;
            ~display_list() override = default;

            void fill(elt::rect, color) override;
            void fill_round_rect(elt::rect, color, int radius) override;
            void stroke_round_rect(elt::rect, color, int radius, int width) override;
            void fill_gradient(elt::rect, const gradient &) override;
            void stroke_rect(elt::rect, color, int width = 1) override;
            void draw_line(elt::pt, elt::pt, color, int width = 1) override;
            void draw_text(elt::rect, std::string_view, color, text_align = text_align::left, font_desc = {}) override;
            void outline(elt::rect, std::span<const outline_point>, color, color) override;
            void push_clip(elt::rect) override;
            void pop_clip() noexcept override;
            void replay(painter &) const;

        private:
            struct fill_cmd {
                    elt::rect _area;
                    color _color;
            };

            struct fill_round_rect_cmd {
                    elt::rect _area;
                    color _color;
                    int _radius;
                    int _border{};
            };

            struct stroke_rect_cmd {
                    elt::rect _area;
                    color _color;
                    int _width;
            };

            struct gradient_cmd {
                    elt::rect _area;
                    gradient _brush;
            };

            struct line_cmd {
                    elt::pt _from;
                    elt::pt _to;
                    color _color;
                    int _width;
            };

            struct text_cmd {
                    elt::rect _area;
                    color _color;
                    text_align _align;
                    font_desc _font;
                    std::string _text;
            };

            struct outline_cmd {
                    elt::rect _area;
                    std::vector<outline_point> _points;
                    color _fg, _bg;
            };

            struct push_clip_cmd {
                    elt::rect _area;
            };

            struct pop_clip_cmd {};

            using command = std::variant<gradient_cmd, fill_cmd, fill_round_rect_cmd, stroke_rect_cmd, line_cmd,
                                         text_cmd, outline_cmd, push_clip_cmd, pop_clip_cmd>;

            void reserve_for(std::size_t extra);

            std::vector<command> _commands;
            std::size_t _open_clips = 0;
    };

}  // namespace elt::gfx
