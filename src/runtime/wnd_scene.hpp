#pragma once

#include <cstdint>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/frame.hpp>

namespace elt::runtime {

    // Shared window/scene wiring. Neither this adapter nor its scene needs a JS runtime.
    class wnd_scene {
        public:
            wnd_scene(ui::wnd &, ui::ctrl_scene &, ui::wnd_decor);

            void route(const ui::wnd_event &);
            void paint(gfx::painter &, elt::rect);
            ui::wnd_hit hit(elt::ptf) const;
            void set_zoom(float zoom);

            float zoom() const noexcept {
                return _zoom;
            }

        private:
            class measurer;

            elt::pt pixels(elt::ptf) const;
            elt::rect bounds() const;
            unsigned dpi() const;
            float effective_scale() const;
            int content_top_px(elt::rect) const;
            ui::frame make_frame(elt::rect) const;
            void layout(elt::rect);
            void pointer(const ui::event::wnd::ptr &);
            void apply(ui::input_result);
            void act(ui::wnd_action);

            bool custom() const noexcept {
                return _decor == ui::wnd_decor::custom;
            }

            ui::wnd &_wnd;
            ui::ctrl_scene &_scene;
            ui::wnd_decor _decor;
            float _zoom{1.0f};
            std::optional<ui::wnd_action> _armed;
            std::optional<elt::rect> _layout_area;
            float _layout_scale{};
            std::uint64_t _layout_rev{};
    };

}  // namespace elt::runtime
