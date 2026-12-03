#pragma once

#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/window_chrome.hpp>

namespace elt::runtime {

    // Shared window/scene wiring. Neither this adapter nor its scene needs a JS runtime.
    class wnd_scene {
        public:
            wnd_scene(ui::wnd &, ui::ctrl_scene &, ui::wnd_decor);

            void route(const ui::wnd_event &);
            void paint(gfx::painter &, fund::rect);
            ui::wnd_hit hit(fund::ptf) const;

        private:
            fund::pt pixels(fund::ptf) const;
            fund::rect bounds() const;
            unsigned dpi() const;
            ui::window_chrome chrome(fund::rect) const;
            void layout(fund::rect);
            void pointer(const ui::event::wnd::ptr &);
            void apply(ui::input_result);
            void act(ui::wnd_action);

            bool custom() const noexcept {
                return _decor == ui::wnd_decor::custom;
            }

            ui::wnd &_wnd;
            ui::ctrl_scene &_scene;
            ui::wnd_decor _decor;
            std::optional<ui::wnd_action> _armed;
    };

}  // namespace elt::runtime
