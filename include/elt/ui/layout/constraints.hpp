#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <elt/fund/geometry.hpp>
#include <limits>

namespace elt::ui::layout {

    // The parent supplies upper bounds, in client pixels for the current pass.
    struct constraints {
            int _max_w{}, _max_h{};

            fund::sz fit(fund::sz desired) const noexcept {
                return {std::clamp(desired._w, 0, std::max(0, _max_w)), std::clamp(desired._h, 0, std::max(0, _max_h))};
            }
    };

    inline int scaled(int value, unsigned dpi) noexcept {
        return static_cast<int>(
            std::clamp<std::int64_t>((static_cast<std::int64_t>(value) * std::clamp(dpi, 48u, 768u) + 48) / 96, 0,
                                     std::numeric_limits<int>::max()));
    }

    // The container can measure or place its immediate children without knowing tree storage.
    class children {
        public:
            virtual ~children() = default;
            virtual std::size_t count() const noexcept = 0;
            virtual fund::sz measure(std::size_t index, constraints room) = 0;
            virtual void arrange(std::size_t index, fund::rect bounds) = 0;
    };

}  // namespace elt::ui::layout
