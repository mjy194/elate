#pragma once

#include <elt/core/event/scope.hpp>
#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <elt/runtime/wnd_tasks.hpp>
#include <elt/ui/event/wnd.hpp>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace elt::ui {
    class wnd;
}

namespace elt {
    class app;
    int run(ui::wnd &);
}  // namespace elt

namespace elt::runtime {
    class react_window;
    class wnd_scene;
    int run_desktop(ui::wnd &, const wnd_tasks &);
}  // namespace elt::runtime

namespace elt::ui {

    enum class wnd_mode { top_level, owned, embedded };

    enum class wnd_state { normal, minimized, maximized };

    enum class wnd_decor { system, custom, none };
    enum class wnd_hit { client, drag, left, right, top, bottom, top_left, top_right, bottom_left, bottom_right };

    struct wnd_caps {
            bool _minimize{};
            bool _maximize{};
            bool _move{};
            bool _resize{};
            bool operator==(const wnd_caps &) const = default;
    };

    struct wnd_hooks {
            std::function<void(const wnd_event &)> _on_event;
            std::function<wnd_hit(elt::ptf)>
                _hit_test;  // Logical client coordinates; synchronous, no window mutations.
    };

    // One logical window; create and use on its UI thread.
    // App-bound windows share their owner's loop. Native handles stay in the backend.
    class wnd final {
        public:
            // Starts hidden; size is in logical units. No callbacks during construction.
            explicit wnd(wnd_decor decor = wnd_decor::custom, wnd_hooks hooks = {}, elt::szf client_sz = {640, 480});
            explicit wnd(elt::app &owner, wnd_decor decor = wnd_decor::custom, wnd_hooks hooks = {},
                         elt::szf client_sz = {640, 480});
            wnd(elt::app &owner, runtime::wnd_tasks tasks, wnd_decor decor = wnd_decor::custom, wnd_hooks hooks = {},
                elt::szf client_sz = {640, 480});
            // Embedded windows share their parent's surface. Bounds are in parent client units.
            wnd(wnd &parent, elt::rect bounds, runtime::wnd_tasks tasks = {}, wnd_hooks hooks = {});
            [[nodiscard]] wnd_mode mode() const noexcept;
            [[nodiscard]] elt::rect bounds() const noexcept; // Embedded coordinates in the logical parent.
            void set_bounds(elt::rect bounds);  // Embedded only; does not resize the native parent.
            // Reparents the same logical window; the host handle and mode change, not its content.
            void detach(wnd &owner, wnd_decor decor = wnd_decor::custom);
            void attach(wnd &parent, elt::rect bounds);
            // Creates a hidden React-backed window (requires ELATE_ENABLE_REACT).
            [[nodiscard]] static wnd create(std::string_view bundle);
            [[nodiscard]] static wnd create(elt::app &owner, std::string_view bundle);
            [[nodiscard]] static wnd create(wnd &parent, elt::rect bounds, std::string_view bundle);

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
            void hide();  // Embedded windows only. Releases capture and removes the surface from composition.
            void req_close();  // Queues the same request as the native close button.
            void close();      // Idempotent; closes without asking again.

            void set_title(std::string_view utf8);
            [[nodiscard]] std::string_view title() const noexcept;
            [[nodiscard]] elt::szf client_sz() const;
            // Physical device pixels per logical 96-DPI pixel. Input and client_sz() stay logical.
            [[nodiscard]] float scale() const;
            // Application content scale, independent of the monitor DPI. Clamped to [0.5, 3].
            [[nodiscard]] float ui_scale() const noexcept;
            void set_ui_scale(float);
            // Physical pixels per UI-scaled logical unit (scale() * ui_scale()).
            [[nodiscard]] float effective_scale() const;
            // Convert window-logical event coordinates (physical / scale()) to physical device pixels.
            [[nodiscard]] elt::pt to_physical(elt::ptf pos) const;
            // Convert window-logical event coordinates to physical pixels, subtract physical offset_px
            // (such as a custom titlebar height), and inverse-map by effective_scale() into UI coordinates.
            [[nodiscard]] elt::pt to_ui(elt::ptf pos, elt::pt offset_px = {}) const;
            [[nodiscard]] wnd_state state() const;
            [[nodiscard]] wnd_caps caps() const;

            // Measure logical text size after rasterizing at the specified physical scale.
            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) const;

            // true means the request was issued, not that the WM accepted it.
            [[nodiscard]] bool req_minimize();
            [[nodiscard]] bool req_maximize();
            [[nodiscard]] bool req_restore();

            // Start only on an explicit user action with the activating button up, on the UI thread.
            // false = unavailable/busy; otherwise one screen_pick result unless the window is destroyed.
            bool can_pick_screen_color() const;  // Capability only; no capture, pixel read or permission request.
            [[nodiscard]] bool pick_screen_color(std::uint64_t request = 0);
            void cancel_screen_pick();

            void req_redraw();  // Queues/coalesces a new frame and its event::wnd::redraw notice.

        private:
            friend class elt::app;
            friend int elt::run(wnd &);
            friend class runtime::wnd_scene;
            friend class runtime::react_window;
            static wnd create_react(elt::app *, std::string_view);
            wnd(elt::app *, std::shared_ptr<runtime::react_window>, wnd_decor, elt::szf);
            wnd(std::shared_ptr<runtime::react_window>, wnd &, elt::rect);
            void bind_react(std::shared_ptr<runtime::react_window>, wnd_decor);
            void attach(elt::app &owner);
            void bind_tasks(runtime::wnd_tasks, std::function<void(const wnd_event &)>);
            core::event_target event_target() const noexcept;

            struct impl;
            std::unique_ptr<impl> _impl;
    };

}  // namespace elt::ui
