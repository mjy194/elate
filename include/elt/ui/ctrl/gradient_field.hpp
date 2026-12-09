#pragma once
#include <elt/core/ctrl/ctrl.hpp>

namespace elt::ui {
    // A controlled one- or two-axis normalized input over an arbitrary gradient. No JS colour model here.
    class gradient_field final : public core::ctrl {
        public:
            bool stops(std::string_view);
            bool bottom(gfx::color);
            bool checker(int);
            bool axes(int);
            bool position(double, bool vertical);
            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void on_paint(gfx::painter &, core::ctrl_props, elt::rect) const override;

            bool focusable() const noexcept override {
                return _axes != 0;
            }

            bool accepts_pointer() const noexcept override {
                return _axes != 0;
            }

            bool on_pointer(core::ptr_phase, bool) noexcept override;
            core::key_result on_pointer_input(core::ptr_phase, bool, elt::pt, elt::rect) noexcept override;
            core::key_result on_key(const core::input::key_event &) noexcept override;

        private:
            gfx::gradient _brush;
            elt::basic_pt<double> _point{};
            std::optional<elt::basic_pt<double>> _last;
            bool _dragging{};
            int _axes{};
    };
}  // namespace elt::ui
