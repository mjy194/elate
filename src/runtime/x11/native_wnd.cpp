#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <x11/native_wnd.hpp>

namespace elt::runtime::x11 {
    namespace {
        constexpr int max_x11_extent = 32767;

        std::string read_resource_manager(Display *display) {
            if (!display)
                return {};
            const ::Window root = DefaultRootWindow(display);
            Atom type = None;
            int format = 0;
            unsigned long count = 0;
            unsigned long remaining = 0;
            unsigned char *data = nullptr;
            long length = 16384;
            for (int attempt = 0; attempt < 2; ++attempt) {
                const int status = XGetWindowProperty(display, root, XA_RESOURCE_MANAGER, 0, length, False, XA_STRING,
                                                      &type, &format, &count, &remaining, &data);
                if (status != Success || !data) {
                    if (data)
                        XFree(data);
                    return {};
                }
                if (type != XA_STRING || format != 8) {
                    XFree(data);
                    return {};
                }
                if (remaining == 0 || attempt == 1) {
                    std::string result(reinterpret_cast<const char *>(data), count);
                    XFree(data);
                    return result;
                }
                XFree(data);
                data = nullptr;
                length += static_cast<long>((remaining + 3) / 4);
            }
            return {};
        }

        float parse_scale_from_resources(const std::string &resources) {
            if (resources.empty())
                return 1.0f;
            static std::once_flag xrm_init;
            std::call_once(xrm_init, [] {
                XrmInitialize();
            });
            XrmDatabase db = XrmGetStringDatabase(resources.c_str());
            if (!db)
                return 1.0f;
            char *type = nullptr;
            XrmValue value{};
            float scale = 1.0f;
            if (XrmGetResource(db, "Xft.dpi", "Xft.Dpi", &type, &value) && value.addr && value.size > 0) {
                const std::size_t len = ::strnlen(value.addr, value.size);
                std::string_view text(value.addr, len);
                while (!text.empty() &&
                       (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n'))
                    text.remove_prefix(1);
                while (!text.empty() &&
                       (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
                    text.remove_suffix(1);
                double dpi = 0.0;
                const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), dpi);
                if (ec == std::errc{} && ptr == text.data() + text.size() && std::isfinite(dpi) && dpi > 0.0)
                    scale = std::clamp(static_cast<float>(dpi / 96.0), 0.5f, 8.0f);
            }
            XrmDestroyDatabase(db);
            return scale;
        }
    }  // namespace

    native_wnd::native_wnd(wnd_decor decor, int width, int height) {
        if (width <= 0 || height <= 0 || width > max_x11_extent || height > max_x11_extent)
            throw std::invalid_argument("invalid window size");
        _display = XOpenDisplay(nullptr);
        if (!_display)
            throw std::runtime_error(
                "Cannot open X display. Run from a Linux desktop session with X11 or XWayland and DISPLAY set.");
        const ::Window root = DefaultRootWindow(_display);
        _handle = XCreateSimpleWindow(_display, root, 0, 0, width, height, 0, 0, 0);
        _protocols = XInternAtom(_display, "WM_PROTOCOLS", False);
        _delete = XInternAtom(_display, "WM_DELETE_WINDOW", False);
        if (!_handle || !XSetWMProtocols(_display, _handle, &_delete, 1)) {
            XCloseDisplay(_display);
            throw std::runtime_error("Could not create the X11 window");
        }
        const auto atom = [&](const char *name) {
            return XInternAtom(_display, name, False);
        };
        _supported = atom("_NET_SUPPORTED");
        _allowed = atom("_NET_WM_ALLOWED_ACTIONS");
        _move_resize = atom("_NET_WM_MOVERESIZE");
        _state = atom("_NET_WM_STATE");
        _wm_state = atom("WM_STATE");
        _max_h = atom("_NET_WM_STATE_MAXIMIZED_HORZ");
        _max_v = atom("_NET_WM_STATE_MAXIMIZED_VERT");
        if (decor != wnd_decor::system) {
            const auto motif = atom("_MOTIF_WM_HINTS");
            // Xlib uses native longs as storage for protocol fields of format 32.
            const unsigned long hints[]{1UL << 1, 0, 0, 0, 0};
            XChangeProperty(_display, _handle, motif, motif, 32, PropModeReplace,
                            reinterpret_cast<const unsigned char *>(hints), 5);
        }
        XSelectInput(_display, root, PropertyChangeMask);
        XSelectInput(_display, _handle,
                     ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                         LeaveWindowMask | PropertyChangeMask | FocusChangeMask | KeyPressMask | KeyReleaseMask);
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

    void native_wnd::resize(int width, int height) {
        if (!_handle || width <= 0 || height <= 0)
            return;
        const int clamped_w = std::min(width, max_x11_extent);
        const int clamped_h = std::min(height, max_x11_extent);
        XResizeWindow(_display, _handle, static_cast<unsigned>(clamped_w), static_cast<unsigned>(clamped_h));
        XFlush(_display);
    }

    float native_wnd::query_scale() const {
        return parse_scale_from_resources(read_resource_manager(_display));
    }

    bool native_wnd::is_dpi_changed(const XEvent &event) const noexcept {
        return _display && event.type == PropertyNotify && event.xany.window == DefaultRootWindow(_display) &&
               event.xproperty.atom == XA_RESOURCE_MANAGER;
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

    void native_wnd::set_owner(::Window owner) {
        if (!alive())
            return;
        if (owner == None)
            XDeleteProperty(_display, _handle, XInternAtom(_display, "WM_TRANSIENT_FOR", False));
        else
            XSetTransientForHint(_display, _handle, owner);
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
        if (is_dpi_changed(event)) {
            if (handler)
                handler(event);
            return;
        }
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
