#include <X11/Xatom.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <stdexcept>
#include <x11/native_wnd.hpp>

namespace elt::runtime::x11 {

    native_wnd::native_wnd(const wnd_config &options, int width, int height) {
        if (width <= 0 || height <= 0)
            throw std::invalid_argument("invalid window size");
        _display = XOpenDisplay(nullptr);
        if (!_display)
            throw std::runtime_error(
                "Cannot open X display. Run from a Linux desktop session with X11 or XWayland and DISPLAY set.");
        _handle = XCreateSimpleWindow(_display, DefaultRootWindow(_display), 0, 0, width, height, 0, 0, 0);
        _protocols = XInternAtom(_display, "WM_PROTOCOLS", False);
        _delete = XInternAtom(_display, "WM_DELETE_WINDOW", False);
        if (!_handle || !XSetWMProtocols(_display, _handle, &_delete, 1)) {
            XCloseDisplay(_display);
            throw std::runtime_error("Could not create the X11 window");
        }
        const auto atom = [&](const char *name) {
            return XInternAtom(_display, name, False);
        };
        set_title(options._title);
        _supported = atom("_NET_SUPPORTED");
        _allowed = atom("_NET_WM_ALLOWED_ACTIONS");
        _move_resize = atom("_NET_WM_MOVERESIZE");
        _state = atom("_NET_WM_STATE");
        _wm_state = atom("WM_STATE");
        _max_h = atom("_NET_WM_STATE_MAXIMIZED_HORZ");
        _max_v = atom("_NET_WM_STATE_MAXIMIZED_VERT");
        if (options._decorations != wnd_decor::system) {
            const auto motif = atom("_MOTIF_WM_HINTS");
            // Xlib uses native longs as storage for protocol fields of format 32.
            const unsigned long hints[]{1UL << 1, 0, 0, 0, 0};
            XChangeProperty(_display, _handle, motif, motif, 32, PropModeReplace,
                            reinterpret_cast<const unsigned char *>(hints), 5);
        }
        XSelectInput(_display, _handle,
                     ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                         PropertyChangeMask | FocusChangeMask | KeyPressMask | KeyReleaseMask);
    }

    native_wnd::~native_wnd() {
        if (_handle)
            XDestroyWindow(_display, _handle);
        XCloseDisplay(_display);
    }

    void native_wnd::show() {
        XMapWindow(_display, _handle);
        XFlush(_display);
    }

    bool native_wnd::has_atom(::Window target, Atom property, Atom item) const {
        Atom type = None;
        int format = 0;
        unsigned long count = 0, remaining = 0;
        unsigned char *values = nullptr;
        const auto status = XGetWindowProperty(_display, target, property, 0, 4096, False, XA_ATOM, &type, &format,
                                               &count, &remaining, &values);
        bool found = false;
        if (status == Success && type == XA_ATOM && format == 32 && values) {
            const auto *atoms = reinterpret_cast<const Atom *>(values);
            found = std::find(atoms, atoms + count, item) != atoms + count;
        }
        if (values)
            XFree(values);
        return found;
    }

    wnd_caps native_wnd::capabilities() const {
        const auto root = DefaultRootWindow(_display);
        const auto action = [&](const char *name) {
            const auto atom = XInternAtom(_display, name, True);
            return atom && has_atom(_handle, _allowed, atom);
        };
        const bool can_max = has_atom(root, _supported, _max_h) && has_atom(root, _supported, _max_v) &&
                             action("_NET_WM_ACTION_MAXIMIZE_HORZ") && action("_NET_WM_ACTION_MAXIMIZE_VERT");
        const bool can_interact = has_atom(root, _supported, _move_resize);
        return {action("_NET_WM_ACTION_MINIMIZE"), can_max, can_interact && action("_NET_WM_ACTION_MOVE"),
                can_interact && action("_NET_WM_ACTION_RESIZE")};
    }

    bool native_wnd::maximized() const {
        return has_atom(_handle, _state, _max_h) && has_atom(_handle, _state, _max_v);
    }

    bool native_wnd::window_state_changed(const XEvent &event) const {
        return event.type == MapNotify || event.type == UnmapNotify ||
               (event.type == PropertyNotify && (event.xproperty.atom == _allowed || event.xproperty.atom == _state ||
                                                 event.xproperty.atom == _wm_state));
    }

    void native_wnd::send_to_manager(Atom type, long a, long b, long c, long d, long e) {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.display = _display;
        event.xclient.window = _handle;
        event.xclient.message_type = type;
        event.xclient.format = 32;
        event.xclient.data.l[0] = a;
        event.xclient.data.l[1] = b;
        event.xclient.data.l[2] = c;
        event.xclient.data.l[3] = d;
        event.xclient.data.l[4] = e;
        XSendEvent(_display, DefaultRootWindow(_display), False, SubstructureRedirectMask | SubstructureNotifyMask,
                   &event);
        XFlush(_display);
    }

    void native_wnd::set_title(std::string_view title) {
        std::string name(title);
        XStoreName(_display, _handle, name.c_str());
        XChangeProperty(_display, _handle, XInternAtom(_display, "_NET_WM_NAME", False),
                        XInternAtom(_display, "UTF8_STRING", False), 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(name.data()), static_cast<int>(name.size()));
        XFlush(_display);
    }

    void native_wnd::req_close() {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.display = _display;
        event.xclient.window = _handle;
        event.xclient.message_type = _protocols;
        event.xclient.format = 32;
        event.xclient.data.l[0] = static_cast<long>(_delete);
        if (!XSendEvent(_display, _handle, False, NoEventMask, &event))
            throw std::runtime_error("could not queue X11 close");
        XFlush(_display);
    }

    bool native_wnd::is_close_req(const XEvent &event) const {
        return event.type == ClientMessage && event.xclient.message_type == _protocols && event.xclient.format == 32 &&
               static_cast<Atom>(event.xclient.data.l[0]) == _delete;
    }

    void native_wnd::close() {
        if (!_handle)
            return;
        XDestroyWindow(_display, _handle);
        _handle = None;
        _mapped = false;
        stop();
        XSync(_display, False);
    }

    bool native_wnd::minimized() const {
        Atom type{};
        int format{};
        unsigned long count{}, remaining{};
        unsigned char *value{};
        const auto status = XGetWindowProperty(_display, _handle, _wm_state, 0, 1, False, _wm_state, &type, &format,
                                               &count, &remaining, &value);
        const bool iconified = status == Success && type == _wm_state && format == 32 && count == 1 && value &&
                               *reinterpret_cast<const long *>(value) == IconicState;
        if (value)
            XFree(value);
        return iconified || has_atom(_handle, _state, XInternAtom(_display, "_NET_WM_STATE_HIDDEN", False));
    }

    bool native_wnd::minimize() {
        const bool sent = XIconifyWindow(_display, _handle, DefaultScreen(_display)) != 0;
        XFlush(_display);
        return sent;
    }

    bool native_wnd::maximize(bool enable) {
        send_to_manager(_state, enable ? 1 : 0, _max_h, _max_v, 1, 0);
        return true;
    }

    bool native_wnd::restore_minimized() {
        XMapRaised(_display, _handle);
        XFlush(_display);
        return true;
    }

    bool native_wnd::begin_interaction(wnd_hit hit, const XButtonEvent &event) {
        int direction;
        switch (hit) {
            case wnd_hit::client:
                return false;
            case wnd_hit::top_left:
                direction = 0;
                break;
            case wnd_hit::top:
                direction = 1;
                break;
            case wnd_hit::top_right:
                direction = 2;
                break;
            case wnd_hit::right:
                direction = 3;
                break;
            case wnd_hit::bottom_right:
                direction = 4;
                break;
            case wnd_hit::bottom:
                direction = 5;
                break;
            case wnd_hit::bottom_left:
                direction = 6;
                break;
            case wnd_hit::left:
                direction = 7;
                break;
            case wnd_hit::drag:
                direction = 8;
                break;
            default:
                return false;
        }
        XUngrabPointer(_display, event.time);
        send_to_manager(_move_resize, event.x_root, event.y_root, direction, event.button, 1);
        return true;
    }

    void native_wnd::dispatch(const XEvent &event, const handler &handler) {
        if (!_running)
            return;
        if (event.type == DestroyNotify && event.xdestroywindow.window == _handle) {
            _handle = None;
            _mapped = false;
            stop();
            if (handler)
                handler(event);
            return;
        }
        if (event.xany.window != _handle)
            return;
        if (event.type == MapNotify)
            _mapped = true;
        if (event.type == UnmapNotify)
            _mapped = false;
        if (handler)
            handler(event);
    }
}  // namespace elt::runtime::x11
