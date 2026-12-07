#pragma once

#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/geom.hpp>

namespace elt::ui {

    class column final : public core::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            bool set_padding(int padding) noexcept;
            bool set_gap(int gap) noexcept;
            bool set_spacing(int padding, int gap) noexcept;
            elt::sz measure(core::ctrl_props, layout::constraints, unsigned dpi, layout::children &) const override;
            void arrange(elt::rect, unsigned dpi, layout::children &) const override;

        private:
            int _padding{};
            int _gap{};
    };

}  // namespace elt::ui
