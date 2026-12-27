#pragma once

#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/ui/wnd.hpp>

#include "uiloop.hpp"

namespace elt::runtime {

    struct wnd_backend_hooks {
            std::function<void(const ui::wnd_event &)> _event;
            std::function<ui::wnd_hit(elt::ptf)> _hit;
            std::function<void(gfx::painter &, elt::rect)> _replay;
            std::function<void()> _damage;
    };

    class wnd_backend {
        public:
            virtual ~wnd_backend() = default;
            virtual void show() = 0;
            virtual void req_close() = 0;
            virtual void close() = 0;
            // Destroy native presentation without reporting logical-window closed.
            virtual void release() = 0;
            // Apply native owner/parentage as a presentation hint only. Logical close and App ownership
            // remain in wnd/app; adapters must not depend on WM cascade behavior.
            virtual void set_owner(wnd_backend *owner) = 0;
            virtual void title(std::string_view) = 0;
            virtual elt::szf client_sz() const = 0;
            virtual float scale() const = 0;
            virtual ui::wnd_state state() const = 0;
            virtual ui::wnd_caps caps() const = 0;
            virtual bool minimize() = 0;
            virtual bool maximize() = 0;
            virtual bool restore() = 0;

            virtual bool can_pick_screen_color() const {
                return false;
            }

            virtual bool pick_screen_color(std::uint64_t request) = 0;
            virtual void cancel_screen_pick() = 0;
            virtual std::optional<elt::rect> surface() const = 0;
            virtual void present() = 0;
            virtual gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) const = 0;

            virtual void check_events() const {}
    };

    std::unique_ptr<wnd_backend> make_wnd_backend(ui::wnd_decor, elt::szf, wnd_backend_hooks);
    std::unique_ptr<uiloop_backend> make_app_loop();
    void attach_window(uiloop_backend &, wnd_backend &, core::event_target lifetime);
    void validate_wnd_title(std::string_view);

}  // namespace elt::runtime
