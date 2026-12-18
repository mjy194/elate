#pragma once

namespace elt {

    struct color {
            unsigned char _red{}, _green{}, _blue{}, _alpha{255};
            constexpr bool operator==(const color &) const = default;
    };

}  // namespace elt

namespace elt::gfx {
    using elt::color;
}
