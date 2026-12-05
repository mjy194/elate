#pragma once

#include <elt/core/controls/ctrl.hpp>
#include <elt/core/geometry.hpp>

namespace elt::ui {

    class column final : public core::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            void set_spacing(int padding, int gap) noexcept;
            elt::sz measure(core::ctrl_props, layout::constraints, unsigned dpi, layout::children &) const override;
            void arrange(elt::rect, unsigned dpi, layout::children &) const override;

        private:
            int _padding{};
            int _gap{};
    };

}  // namespace elt::ui
