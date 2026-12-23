#pragma once

#include <elt/gfx/font.hpp>
#include <elt/ui/wnd.hpp>

namespace elt::runtime {

    class window_text_measurer final : public gfx::text_measurer {
        public:
            window_text_measurer(const ui::wnd &window, float scale) noexcept : _window(window), _scale(scale) {}

            gfx::text_metrics measure_text(std::string_view text, gfx::font_desc font) const override {
                return _window.measure_text(text, font, _scale);
            }

        private:
            const ui::wnd &_window;
            float _scale;
    };

}  // namespace elt::runtime
