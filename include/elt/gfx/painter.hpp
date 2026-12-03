#pragma once

#include <elt/fund/geometry.hpp>
#include <string_view>

namespace elt::gfx {
    struct color {
            unsigned char _red, _green, _blue;
    };

    // Input is in client pixels. The primitive text API is not a text layout engine.
    class painter {
        public:
            virtual ~painter() = default;
            virtual void fill(fund::rect, color) = 0;
            virtual void text_centered(fund::rect, std::string_view utf8, color) = 0;
    };
}  // namespace elt::gfx
