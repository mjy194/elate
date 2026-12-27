#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <bit>
#include <memory>
#include <stdexcept>
#include <string>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {

        class target {
            public:
                explicit target(std::string_view title) : _display(XOpenDisplay(nullptr), XCloseDisplay) {
                    if (!_display)
                        throw std::runtime_error("cannot open X11 test connection");
                    _window = find(DefaultRootWindow(_display.get()), title, 0);
                    if (!_window)
                        throw std::runtime_error("X11 test window not found");
                }

                Display *display() const {
                    return _display.get();
                }

                ::Window wnd() const {
                    return _window;
                }

                void sync() const {
                    XSync(display(), False);
                }

            private:
                ::Window find(::Window root, std::string_view title, int depth) {
                    if (depth > 10)
                        return None;
                    ::Window top{}, parent{}, *children{};
                    unsigned count{};
                    if (!XQueryTree(display(), root, &top, &parent, &children, &count))
                        return None;
                    const std::unique_ptr<::Window, decltype(&XFree)> cleanup(children, XFree);
                    for (unsigned i = 0; i < count; ++i) {
                        char *name{};
                        if (XFetchName(display(), children[i], &name) && name) {
                            const bool matches = title == name;
                            XFree(name);
                            if (matches)
                                return children[i];
                        }
                        if (const auto found = find(children[i], title, depth + 1))
                            return found;
                    }
                    return None;
                }

                std::unique_ptr<Display, decltype(&XCloseDisplay)> _display;
                ::Window _window{};
        };

    }  // namespace

    struct dpi_override::state {
            std::unique_ptr<Display, decltype(&XCloseDisplay)> _display{nullptr, XCloseDisplay};
            bool _had_previous{};
            std::string _previous;
    };

    dpi_override::dpi_override() : _state(std::make_unique<state>()) {
        _state->_display.reset(XOpenDisplay(nullptr));
        if (!_state->_display)
            return;
        Atom type = None;
        int format = 0;
        unsigned long count = 0;
        unsigned long remaining = 0;
        unsigned char *data = nullptr;
        const int status =
            XGetWindowProperty(_state->_display.get(), DefaultRootWindow(_state->_display.get()), XA_RESOURCE_MANAGER,
                               0, 16384, False, XA_STRING, &type, &format, &count, &remaining, &data);
        if (status == Success && type == XA_STRING && format == 8 && data) {
            _state->_had_previous = true;
            _state->_previous.assign(reinterpret_cast<const char *>(data), count);
        }
        if (data)
            XFree(data);
    }

    dpi_override::~dpi_override() {
        if (!_state || !_state->_display)
            return;
        Display *display = _state->_display.get();
        const ::Window root = DefaultRootWindow(display);
        if (_state->_had_previous) {
            XChangeProperty(display, root, XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                            reinterpret_cast<const unsigned char *>(_state->_previous.data()),
                            static_cast<int>(_state->_previous.size()));
        } else {
            XDeleteProperty(display, root, XA_RESOURCE_MANAGER);
        }
        XSync(display, False);
    }

    bool dpi_override::active() const noexcept {
        return _state && _state->_display != nullptr;
    }

    void dpi_override::set_dpi(int dpi) {
        if (!active())
            return;
        Display *display = _state->_display.get();
        const std::string text = "Xft.dpi:\t" + std::to_string(dpi) + "\n";
        XChangeProperty(display, DefaultRootWindow(display), XA_RESOURCE_MANAGER, XA_STRING, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(text.data()), static_cast<int>(text.size()));
        XSync(display, False);
    }

    void verify_decor(std::string_view title, ui::wnd_decor decor) {
        target window(title);
        const auto atom = XInternAtom(window.display(), "_MOTIF_WM_HINTS", False);
        Atom type{};
        int format{};
        unsigned long count{}, remaining{};
        unsigned char *data{};
        const auto status = XGetWindowProperty(window.display(), window.wnd(), atom, 0, 5, False, atom, &type, &format,
                                               &count, &remaining, &data);
        const std::unique_ptr<unsigned char, decltype(&XFree)> cleanup(data, XFree);
        const bool hidden = status == Success && type == atom && format == 32 && count >= 3 && data &&
                            (reinterpret_cast<const unsigned long *>(data)[0] & 2u) &&
                            reinterpret_cast<const unsigned long *>(data)[2] == 0;
        if (hidden != (decor != ui::wnd_decor::system))
            throw std::runtime_error("X11 decoration hint mismatch");
    }

    void button(std::string_view title, bool down, int x, int y) {
        target window(title);
        XEvent event{};
        event.xbutton.type = down ? ButtonPress : ButtonRelease;
        event.xbutton.display = window.display();
        event.xbutton.window = window.wnd();
        event.xbutton.root = DefaultRootWindow(window.display());
        event.xbutton.x = x;
        event.xbutton.y = y;
        event.xbutton.button = Button1;
        event.xbutton.same_screen = True;
        if (!XSendEvent(window.display(), window.wnd(), False, down ? ButtonPressMask : ButtonReleaseMask, &event))
            throw std::runtime_error("failed to send X11 test input");
        window.sync();
    }

    void key(std::string_view title, core::input::key_code key, bool down, bool) {
        using core::input::key_code;
        target window(title);
        const auto symbol = key == key_code::tab ? XK_Tab : key == key_code::enter ? XK_Return : XK_space;
        XEvent event{};
        event.xkey.type = down ? KeyPress : KeyRelease;
        event.xkey.display = window.display();
        event.xkey.window = window.wnd();
        event.xkey.root = DefaultRootWindow(window.display());
        event.xkey.keycode = XKeysymToKeycode(window.display(), symbol);
        event.xkey.same_screen = True;
        if (!event.xkey.keycode ||
            !XSendEvent(window.display(), window.wnd(), False, down ? KeyPressMask : KeyReleaseMask, &event))
            throw std::runtime_error("could not request X11 key event");
        window.sync();
    }

    void damage(std::string_view title) {
        target window(title);
        XClearArea(window.display(), window.wnd(), 0, 0, 0, 0, True);
        window.sync();
    }

    void resize(std::string_view title, int width, int height) {
        target window(title);
        XResizeWindow(window.display(), window.wnd(), static_cast<unsigned>(width), static_cast<unsigned>(height));
        window.sync();
    }

    void close(std::string_view title) {
        target window(title);
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.display = window.display();
        event.xclient.window = window.wnd();
        event.xclient.message_type = XInternAtom(window.display(), "WM_PROTOCOLS", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = static_cast<long>(XInternAtom(window.display(), "WM_DELETE_WINDOW", False));
        if (!XSendEvent(window.display(), window.wnd(), False, NoEventMask, &event))
            throw std::runtime_error("failed to send X11 test close");
        window.sync();
    }

    bool viewable(std::string_view title) {
        try {
            target window(title);
            XWindowAttributes attributes{};
            return XGetWindowAttributes(window.display(), window.wnd(), &attributes) &&
                   attributes.map_state == IsViewable;
        } catch (const std::runtime_error &) {
            return false;
        }
    }

    bool pixel(std::string_view title, int x, int y, gfx::color expected) {
        target window(title);
        auto *image = XGetImage(window.display(), window.wnd(), x, y, 1, 1, AllPlanes, ZPixmap);
        if (!image)
            return false;
        const auto actual = XGetPixel(image, 0, 0);
        const auto part = [](unsigned long mask, unsigned char value) {
            const auto shift = std::countr_zero(mask);
            return (((mask >> shift) * value + 127) / 255) << shift;
        };
        const auto *visual = DefaultVisual(window.display(), DefaultScreen(window.display()));
        const auto color = part(visual->red_mask, expected._red) | part(visual->green_mask, expected._green) |
                           part(visual->blue_mask, expected._blue);
        XDestroyImage(image);
        return actual == color;
    }

}  // namespace elt::test::desktop
