#pragma once

#include <algorithm>
#include <cmath>
#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <elt/gfx/gradient.hpp>
#include <elt/gfx/outline.hpp>
#include <limits>
#include <string_view>

namespace elt::gfx {
    // Input is in the painter's coordinate space. The primitive text API is not a text layout engine.
    class painter {
        public:
            virtual ~painter() = default;
            virtual void fill(elt::rect, color) = 0;
            virtual void fill_gradient(elt::rect, const gradient &);
            // Fill and border use source-over. Whole-control/group opacity is a separate operation.
            virtual void fill_round_rect(elt::rect, color, int radius);
            virtual void stroke_round_rect(elt::rect, color, int radius, int width);
            virtual void stroke_rect(elt::rect, color, int width = 1) = 0;
            virtual void draw_line(elt::pt, elt::pt, color, int width = 1) = 0;
            virtual void draw_text(elt::rect, std::string_view utf8, color, text_align = text_align::left,
                                   font_desc = {}) = 0;
            // Leave outlines un-rasterized until after scaling. The default portable renderer uses fill
            // for known solid backdrops. Backends override blend_mask for transparent/variable backdrops.
            virtual void outline(elt::rect, std::span<const outline_point>, color fg, color bg);
            virtual void push_clip(elt::rect) = 0;
            virtual void pop_clip() noexcept = 0;

            void text_centered(elt::rect area, std::string_view utf8, color pigment, font_desc font = {}) {
                draw_text(area, utf8, pigment, text_align::center, font);
            }

        protected:
            void round_rect(elt::rect, color, int radius, int border);
            virtual void blend_mask(elt::rect box, std::span<const unsigned char> coverage, color fg, color bg);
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

    inline int scale_coord(int value, float scale, int offset = 0) noexcept {
        const double safe_scale = std::isfinite(scale) && scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const double scaled = std::round(static_cast<double>(value) * safe_scale) + static_cast<double>(offset);
        constexpr double min_val = static_cast<double>(std::numeric_limits<int>::min());
        constexpr double max_val = static_cast<double>(std::numeric_limits<int>::max());
        return static_cast<int>(std::clamp(scaled, min_val, max_val));
    }

    // Bounded exact inverse of scale_coord for finite positive scales within non-saturated int range.
    inline int unscale_coord(int pixel, float scale, int offset = 0) noexcept {
        const double safe_scale = std::isfinite(scale) && scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const double shifted = static_cast<double>(pixel) - static_cast<double>(offset);
        const double approx = std::floor((shifted + 0.5) / safe_scale);
        constexpr double min_val = static_cast<double>(std::numeric_limits<int>::min());
        constexpr double max_val = static_cast<double>(std::numeric_limits<int>::max());
        int logical = static_cast<int>(std::clamp(approx, min_val, max_val));
        for (int step = 0; step < 4; ++step) {
            if (logical >= std::numeric_limits<int>::max() || scale_coord(logical + 1, scale, offset) > pixel) {
                break;
            }
            ++logical;
        }
        for (int step = 0; step < 4; ++step) {
            if (logical <= std::numeric_limits<int>::min() || scale_coord(logical, scale, offset) <= pixel) {
                break;
            }
            --logical;
        }
        return logical;
    }

    // Converts window-logical coordinates (physical / device_scale) to physical device pixels.
    inline elt::pt window_to_physical(elt::ptf pos, float device_scale) noexcept {
        const double safe_sys =
            std::isfinite(device_scale) && device_scale > 0.0f ? static_cast<double>(device_scale) : 1.0;
        constexpr double min_val = static_cast<double>(std::numeric_limits<int>::min());
        constexpr double max_val = static_cast<double>(std::numeric_limits<int>::max());
        return {static_cast<int>(std::clamp(std::round(static_cast<double>(pos._x) * safe_sys), min_val, max_val)),
                static_cast<int>(std::clamp(std::round(static_cast<double>(pos._y) * safe_sys), min_val, max_val))};
    }

    // Converts window-logical coordinates into UI-scaled logical coordinates after subtracting a
    // physical-pixel origin offset (e.g. a custom titlebar's physical height). Exact inverse of scaled_painter.
    inline elt::pt window_to_ui(elt::ptf pos, float device_scale, float ui_scale, elt::pt offset_px = {}) noexcept {
        const float safe_sys = std::isfinite(device_scale) && device_scale > 0.0f ? device_scale : 1.0f;
        const float safe_ui = std::isfinite(ui_scale) && ui_scale > 0.0f ? ui_scale : 1.0f;
        const float eff = safe_sys * safe_ui;
        const auto px = window_to_physical(pos, safe_sys);
        return {unscale_coord(px._x, eff, offset_px._x), unscale_coord(px._y, eff, offset_px._y)};
    }

    // Maps logical coordinates (dp) into physical coordinates with edge-aligned rounding.
    class scaled_painter final : public painter {
        public:
            scaled_painter(painter &target, float scale, elt::pt offset = {}) noexcept
                : _target(target), _scale(std::isfinite(scale) && scale > 0.0f ? scale : 1.0f), _offset(offset) {}

            void fill(elt::rect area, color pigment) override {
                _target.fill(map_rect(area), pigment);
            }

            void fill_gradient(elt::rect area, const gradient &brush) override {
                auto scaled = brush;
                scaled._cell = map_width(brush._cell);
                scaled._radius = map_width(brush._radius);
                scaled._border_width = map_width(brush._border_width);
                _target.fill_gradient(map_rect(area), scaled);
            }

            void fill_round_rect(elt::rect area, color pigment, int radius) override {
                _target.fill_round_rect(map_rect(area), pigment, map_width(radius));
            }

            void stroke_round_rect(elt::rect area, color pigment, int radius, int width) override {
                _target.stroke_round_rect(map_rect(area), pigment, map_width(radius), map_width(width));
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

            void outline(elt::rect area, std::span<const outline_point> points, color fg, color bg) override {
                _target.outline(map_rect(area), points, fg, bg);
            }

            void push_clip(elt::rect area) override {
                _target.push_clip(map_rect(area));
            }

            void pop_clip() noexcept override {
                _target.pop_clip();
            }

        private:
            int map_width(int width) const noexcept {
                if (width <= 0)
                    return 0;
                return std::max(1, scale_coord(width, _scale));
            }

            elt::pt map_pt(elt::pt point) const noexcept {
                return {scale_coord(point._x, _scale, _offset._x), scale_coord(point._y, _scale, _offset._y)};
            }

            elt::rect map_rect(elt::rect area) const noexcept {
                if (area.empty())
                    return {};
                return {scale_coord(area._left, _scale, _offset._x), scale_coord(area._top, _scale, _offset._y),
                        scale_coord(area._right, _scale, _offset._x), scale_coord(area._bottom, _scale, _offset._y)};
            }

            font_desc map_font(font_desc font) const noexcept {
                font._size_dp = std::max(1, scale_coord(font._size_dp, _scale));
                return font;
            }

            painter &_target;
            float _scale;
            elt::pt _offset;
    };
}  // namespace elt::gfx
