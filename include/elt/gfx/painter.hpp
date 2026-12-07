#pragma once

#include <elt/core/geom.hpp>
#include <string_view>

namespace elt::gfx {
    struct color {
            unsigned char _red, _green, _blue;
    };

    enum class text_align { left, center, right };

    // Input is in client pixels. The primitive text API is not a text layout engine.
    class painter {
        public:
            virtual ~painter() = default;
            virtual void fill(elt::rect, color) = 0;
            virtual void stroke_rect(elt::rect, color, int width = 1) = 0;
            virtual void draw_line(elt::pt, elt::pt, color, int width = 1) = 0;
            virtual void draw_text(elt::rect, std::string_view utf8, color, text_align = text_align::left) = 0;
            virtual void push_clip(elt::rect) = 0;
            virtual void pop_clip() noexcept = 0;

            void text_centered(elt::rect area, std::string_view utf8, color pigment) {
                draw_text(area, utf8, pigment, text_align::center);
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
}  // namespace elt::gfx
