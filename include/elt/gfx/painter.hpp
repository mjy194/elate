#pragma once

#include <algorithm>
#include <cmath>
#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <limits>
#include <string_view>

namespace elt::gfx {
    struct color {
            unsigned char _red, _green, _blue;
    };

    enum class text_align { left, center, right };

    // Input is in the painter's coordinate space. The primitive text API is not a text layout engine.
    class painter {
        public:
            virtual ~painter() = default;
            virtual void fill(elt::rect, color) = 0;
            virtual void stroke_rect(elt::rect, color, int width = 1) = 0;
            virtual void draw_line(elt::pt, elt::pt, color, int width = 1) = 0;
            virtual void draw_text(elt::rect, std::string_view utf8, color, text_align = text_align::left,
                                   font_desc = {}) = 0;
            virtual void push_clip(elt::rect) = 0;
            virtual void pop_clip() noexcept = 0;

            void text_centered(elt::rect area, std::string_view utf8, color pigment, font_desc font = {}) {
                draw_text(area, utf8, pigment, text_align::center, font);
            }
    };

    class clip_guard {
        public:
            clip_guard(painter &target, elt::rect area) : _target(target) {
                _target.push_clip(area);
            }

            ~clip_guard() noexcept {
                _target.pop_clip();
            }

            clip_guard(const clip_guard &) = delete;
            clip_guard &operator=(const clip_guard &) = delete;

        private:
            painter &_target;
    };

    // Maps logical coordinates (dp) into physical coordinates with edge-aligned rounding.
    class scaled_painter final : public painter {
        public:
            scaled_painter(painter &target, float scale, elt::pt offset = {}) noexcept
                : _target(target), _scale(scale > 0.0f ? scale : 1.0f), _offset(offset) {}

            void fill(elt::rect area, color pigment) override {
                _target.fill(map_rect(area), pigment);
            }

            void stroke_rect(elt::rect area, color pigment, int width = 1) override {
                _target.stroke_rect(map_rect(area), pigment, map_width(width));
            }

            void draw_line(elt::pt from, elt::pt to, color pigment, int width = 1) override {
                _target.draw_line(map_pt(from), map_pt(to), pigment, map_width(width));
            }

            void draw_text(elt::rect area, std::string_view utf8, color pigment, text_align align = text_align::left,
                           font_desc font = {}) override {
                _target.draw_text(map_rect(area), utf8, pigment, align, map_font(font));
            }

            void push_clip(elt::rect area) override {
                _target.push_clip(map_rect(area));
            }

            void pop_clip() noexcept override {
                _target.pop_clip();
            }

        private:
            int map_axis(int value, int offset) const noexcept {
                const double scaled = std::round(static_cast<double>(value) * _scale) + static_cast<double>(offset);
                constexpr double min_val = static_cast<double>(std::numeric_limits<int>::min());
                constexpr double max_val = static_cast<double>(std::numeric_limits<int>::max());
                return static_cast<int>(std::clamp(scaled, min_val, max_val));
            }

            int map_width(int width) const noexcept {
                if (width <= 0)
                    return 0;
                return std::max(1, map_axis(width, 0));
            }

            elt::pt map_pt(elt::pt point) const noexcept {
                return {map_axis(point._x, _offset._x), map_axis(point._y, _offset._y)};
            }

            elt::rect map_rect(elt::rect area) const noexcept {
                if (area.empty())
                    return {};
                return {map_axis(area._left, _offset._x), map_axis(area._top, _offset._y),
                        map_axis(area._right, _offset._x), map_axis(area._bottom, _offset._y)};
            }

            font_desc map_font(font_desc font) const noexcept {
                return {std::max(1, map_axis(font._size_dp, 0)), font._weight};
            }

            painter &_target;
            float _scale;
            elt::pt _offset;
    };
}  // namespace elt::gfx
