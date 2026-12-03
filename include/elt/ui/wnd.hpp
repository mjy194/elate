#pragma once

#include <elt/core/event/scope.hpp>
#include <elt/fund/geometry.hpp>
#include <elt/ui/event/wnd.hpp>
#include <elt/ui/wnd_config.hpp>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace elt::ui {
    class wnd;
}

namespace elt {
    int run(ui::wnd &);
}

namespace elt::runtime {
    struct desktop_hooks;
    class react_window;
    int run_desktop(ui::wnd &, const desktop_hooks &);
}  // namespace elt::runtime

namespace elt::ui {

    enum class wnd_state { normal, minimized, maximized };

    struct wnd_opts {
            std::string _title{"Elate"};  // UTF-8
            // Client size in logical units, not device pixels.
            fund::szf _client_sz{640, 480};
            wnd_decor _decor{wnd_decor::custom};  // Creation-time only.
    };

    struct wnd_caps {
            bool _minimize{};
            bool _maximize{};
            bool _move{};
            bool _resize{};
            bool operator==(const wnd_caps &) const = default;
    };

    struct wnd_hooks {
            std::function<void(const wnd_event &)> _on_event;
            std::function<wnd_hit(fund::ptf)>
                _hit_test;  // Logical client coordinates; synchronous, no window mutations.
    };

    // One top-level native window; create and use on its UI thread.
    // Drive notifications with runtime::run_desktop(). Native handles stay in the backend.
    class wnd final {
        public:
            explicit wnd(wnd_opts, wnd_hooks = {});  // Starts hidden; no callbacks during construction.
            // Creates a hidden React-backed window. Link Elate::react_desktop.
            [[nodiscard]] static wnd create(std::string_view bundle);

            template <class event_t, class handler_t>
            [[nodiscard]] core::subscription on(handler_t &&handler) {
                using payload = std::remove_cvref_t<event_t>;
                static_assert(
                    []<class... events_t>(std::variant<events_t...> *) {
                        return (std::is_same_v<payload, events_t> || ...);
                    }(static_cast<wnd_event *>(nullptr)),
                    "expected a window event type");
                return event_target().on<payload>(std::forward<handler_t>(handler));
            }

            ~wnd();  // Releases resources without calling application hooks.
            wnd(const wnd &) = delete;
            wnd &operator=(const wnd &) = delete;

            void show();
            void req_close();  // Queues the same request as the native close button.
            void close();      // Idempotent; closes without asking again.

            void set_title(std::string_view utf8);
            [[nodiscard]] std::string_view title() const noexcept;
            [[nodiscard]] fund::szf client_sz() const;
            [[nodiscard]] float scale() const;
            [[nodiscard]] wnd_state state() const;
            [[nodiscard]] wnd_caps caps() const;

            // true means the request was issued, not that the WM accepted it.
            [[nodiscard]] bool req_minimize();
            [[nodiscard]] bool req_maximize();
            [[nodiscard]] bool req_restore();

            void req_redraw();  // Queues/coalesces a new frame and its event::wnd::redraw notice.

        private:
            friend int elt::run(wnd &);
            wnd(std::shared_ptr<runtime::react_window>, wnd_opts);
            void bind_desktop(runtime::desktop_hooks, std::function<void(const wnd_event &)>);
            core::event_target event_target() const noexcept;

            friend int runtime::run_desktop(wnd &, const runtime::desktop_hooks &);
            struct impl;
            std::unique_ptr<impl> _impl;
    };

}  // namespace elt::ui
