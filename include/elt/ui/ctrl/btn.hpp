#pragma once

#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/geom.hpp>

namespace elt::ui {

    class btn final : public core::ctrl {
        public:
            static constexpr gfx::color normal_fill{34, 76, 171};

            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void on_paint(gfx::painter &, core::ctrl_props, elt::rect) const override;

            bool focusable() const noexcept override {
                return true;
            }

            void on_focus(bool active) noexcept override;
            core::key_result on_key(const core::input::key_event &) noexcept override;

            bool accepts_pointer() const noexcept override {
                return true;
            }

            bool on_pointer(core::ptr_phase, bool inside) noexcept override;

        private:
            bool _held{};
            bool _pressed{}, _key_held{};
    };

}  // namespace elt::ui
