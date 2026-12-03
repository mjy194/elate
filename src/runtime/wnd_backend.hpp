#pragma once

#include <elt/fund/geometry.hpp>
#include <elt/runtime/desktop.hpp>
#include <elt/ui/wnd.hpp>

#include "uiloop.hpp"

namespace elt::runtime {

    struct wnd_backend_hooks {
            std::function<void(const ui::wnd_event &)> _event;
            std::function<ui::wnd_hit(fund::ptf)> _hit;
            std::function<void(gfx::painter &, fund::rect)> _replay;
            std::function<void()> _damage;
    };

    class wnd_backend {
        public:
            virtual ~wnd_backend() = default;
            virtual void show() = 0;
            virtual void req_close() = 0;
            virtual void close() = 0;
            virtual void title(std::string_view) = 0;
            virtual fund::szf client_sz() const = 0;
            virtual float scale() const = 0;
            virtual ui::wnd_state state() const = 0;
            virtual ui::wnd_caps caps() const = 0;
            virtual bool minimize() = 0;
            virtual bool maximize() = 0;
            virtual bool restore() = 0;
            virtual std::optional<fund::rect> surface() const = 0;
            virtual void present() = 0;
            virtual std::unique_ptr<uiloop_backend> make_uiloop() = 0;

            virtual void check_events() const {}
    };

    std::unique_ptr<wnd_backend> make_wnd_backend(const ui::wnd_opts &, wnd_backend_hooks);
    void validate_wnd_title(std::string_view);

}  // namespace elt::runtime
