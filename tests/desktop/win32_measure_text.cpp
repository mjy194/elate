#include <iostream>
#include <limits>
#include <render/win32/gdi.hpp>
#include <stdexcept>
#include <string_view>

namespace elt::test::desktop {

    namespace {

        void expect(bool condition, const char *message) {
            if (!condition)
                throw std::runtime_error(message);
        }

    }  // namespace

    int run_win32_measure_text() {
        try {
            const elt::gfx::font_desc font{14};
            const auto empty = elt::render::gdi::measure_text("", font, 1.0f);
            expect(empty._size._w == 0 && empty._size._h == 0 && empty._ascent == 0,
                   "measure_text should return empty metrics for empty string");

            const std::string_view sample = "Elate Win32 Measure";
            const auto baseline = elt::render::gdi::measure_text(sample, font, 1.0f);
            expect(baseline._size._w > 0 && baseline._size._h > 0 && baseline._ascent > 0,
                   "measure_text should return positive metrics at scale 1.0");

            const float invalid_scales[] = {
                std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity(),
                std::numeric_limits<float>::quiet_NaN(),
                0.0f,
                -2.0f,
            };
            for (const float invalid_scale : invalid_scales) {
                const auto fallback = elt::render::gdi::measure_text(sample, font, invalid_scale);
                expect(fallback._size == baseline._size && fallback._ascent == baseline._ascent,
                       "measure_text should fall back to scale 1.0 for non-finite or non-positive scales");
            }
        } catch (const std::exception &error) {
            std::cerr << "Elate Win32 measure_text test: " << error.what() << '\n';
            return 1;
        }
        return 0;
    }

}  // namespace elt::test::desktop
