#pragma once

#include <X11/Xlib.h>

#include <elt/ui/wnd.hpp>
#include <functional>

namespace elt::runtime::x11 {
    using ui::wnd_caps;
    using ui::wnd_decor;
    using ui::wnd_hit;

    // Owns the X connection and one top-level window. Use on the UI thread.
    class native_wnd {
        public:
            using handler = std::function<void(const XEvent &)>;

            native_wnd(wnd_decor, int width, int height);
            ~native_wnd();
            native_wnd(const native_wnd &) = delete;
            native_wnd &operator=(const native_wnd &) = delete;

            Display *display() const noexcept {
                return _display;
            }

            ::Window handle() const noexcept {
                return _handle;
            }

            bool mapped() const noexcept {
                return _mapped;
            }

            void show();
            void resize(int width, int height);
            float query_scale() const;
            bool is_dpi_changed(const XEvent &) const noexcept;
            wnd_caps capabilities() const;
            void set_title(std::string_view);
            void set_owner(::Window);
            void req_close();
            void close();
            bool is_close_req(const XEvent &) const;
            bool minimized() const;
            bool maximized() const;
            bool minimize();
            bool maximize(bool);
            bool restore_minimized();
            bool begin_interaction(wnd_hit, const XButtonEvent &);
            bool window_state_changed(const XEvent &) const;

            void stop() noexcept {
                _running = false;
            }

            bool alive() const noexcept {
                return _running;
            }

            void dispatch(const XEvent &, const handler &);

        private:
            Display *_display = nullptr;
            ::Window _handle = None;
            Atom _protocols = None;
            Atom _delete = None;
            Atom _supported = None, _allowed = None, _state = None;
            Atom _move_resize = None, _max_h = None, _max_v = None, _wm_state = None;
            void send_to_manager(Atom, long, long, long, long, long);
            bool has_atom(::Window, Atom property, Atom item) const;
            bool _running = true;
            bool _mapped = false;
    };

}  // namespace elt::runtime::x11
