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

            int padding() const noexcept {
                return _padding;
            }

            int gap() const noexcept {
                return _gap;
            }

            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void arrange(elt::rect, layout::children &) const override;

        private:
            int _padding{};
            int _gap{};
    };

}  // namespace elt::ui
