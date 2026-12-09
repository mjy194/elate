#pragma once

#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/geom.hpp>

namespace elt::ui {

    class column final : public core::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            bool focusable() const noexcept override {
                return _focusable;
            }

            bool accepts_pointer() const noexcept override {
                return _focusable;
            }

            bool set_focusable(bool) noexcept;
            bool set_gap(int gap) noexcept;
            bool set_spacing(int padding, int gap) noexcept;

            int gap() const noexcept {
                return _gap;
            }

            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void arrange(elt::rect, layout::children &) const override;

        private:
            int _gap{};
            bool _focusable{};
    };

}  // namespace elt::ui
