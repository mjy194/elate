#pragma once

#include <elt/core/ctrl/ctrl.hpp>

namespace elt::ui {
    // The value and keyboard step are normalized to [0, 1]. Slider owns pointer capture state.
    class slider final : public core::ctrl {
        public:
            double value() const noexcept {
                return _value;
            }

            bool set_value(double value) noexcept;
            // Controlled input proposes changes without modifying the committed value.
            void set_controlled(bool controlled) noexcept;
            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void on_paint(gfx::painter &, core::ctrl_props, elt::rect) const override;

            bool focusable() const noexcept override {
                return true;
            }

            bool accepts_pointer() const noexcept override {
                return true;
            }

            bool on_pointer(core::ptr_phase, bool) noexcept override;
            core::key_result on_pointer_input(core::ptr_phase, bool, elt::pt, elt::rect) noexcept override;
            core::key_result on_key(const core::input::key_event &) noexcept override;

            bool set_track_only(bool value) noexcept {
                if (_track_only == value)
                    return false;
                _track_only = value;
                mark_dirty(core::dirty_flag::paint);
                return true;
            }

        private:
            bool _track_only{};
            std::optional<double> propose(double value) noexcept;
            double _value{};
            bool _dragging{}, _controlled{};
            std::optional<double> _drag_value;
    };
}  // namespace elt::ui
