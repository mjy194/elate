#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#ifdef ELATE_TEST_DESKTOP_PICK
#include <X11/extensions/XTest.h>
#endif
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <bit>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        using namespace std::chrono_literals;

        void wait_until(const auto &ready, const char *error) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            do {
                if (ready())
                    return;
                std::this_thread::sleep_for(20ms);
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error(error);
        }

        ::Window find_viewable(Display *display, std::string_view title) {
            // A closing modal can disappear between XQueryTree and the attribute query.
            XGrabServer(display);

            struct server_lock {
                    Display *_display;

                    ~server_lock() {
                        XUngrabServer(_display);
                        XFlush(_display);
                    }
            } lock{display};

            ::Window root{}, parent{}, *windows{};
            unsigned count{};
            if (!XQueryTree(display, DefaultRootWindow(display), &root, &parent, &windows, &count))
                return None;
            const std::unique_ptr<::Window, decltype(&XFree)> cleanup(windows, XFree);
            for (unsigned i = 0; i < count; ++i) {
                char *name{};
                XFetchName(display, windows[i], &name);
                const std::unique_ptr<char, decltype(&XFree)> storage(name, XFree);
                XWindowAttributes attributes{};
                if (name && title == name && XGetWindowAttributes(display, windows[i], &attributes) &&
                    attributes.map_state == IsViewable)
                    return windows[i];
            }
            return None;
        }

        void press_key(Display *display, ::Window window, KeySym key, unsigned mods = 0) {
            XEvent event{};
            event.xkey.display = display;
            event.xkey.window = window;
            event.xkey.root = DefaultRootWindow(display);
            event.xkey.state = mods;
            event.xkey.keycode = XKeysymToKeycode(display, key);
            event.xkey.same_screen = True;
            event.type = KeyPress;
            if (!event.xkey.keycode || !XSendEvent(display, window, False, KeyPressMask, &event))
                throw std::runtime_error("could not send Viewer test key");
            if (mods) {
                event.type = KeyRelease;
                XSendEvent(display, window, False, KeyReleaseMask, &event);
            }
            XFlush(display);
        }

        unsigned long map_color(Display *display, gfx::color expected) {
            const auto part = [](unsigned long mask, unsigned char value) {
                const auto shift = std::countr_zero(mask);
                return (((mask >> shift) * value + 127) / 255) << shift;
            };
            const auto *visual = DefaultVisual(display, DefaultScreen(display));
            return part(visual->red_mask, expected._red) | part(visual->green_mask, expected._green) |
                   part(visual->blue_mask, expected._blue);
        }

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
        const auto color = map_color(window.display(), expected);
        XDestroyImage(image);
        return actual == color;
    }

    struct child_process::state {
            pid_t _pid{-1};
    };

    child_process::child_process(const std::filesystem::path &executable, const std::filesystem::path &argument)
        : _state(std::make_unique<state>()) {
        const auto exe = executable.string();
        const auto arg = argument.string();
        _state->_pid = fork();
        if (_state->_pid == 0) {
            execl(exe.c_str(), exe.c_str(), arg.c_str(), static_cast<const char *>(nullptr));
            _exit(127);
        }
        if (_state->_pid < 0)
            throw std::runtime_error("could not start Viewer test");
    }

    child_process::~child_process() {
        if (!_state || _state->_pid <= 0)
            return;
        kill(_state->_pid, SIGTERM);
        waitpid(_state->_pid, nullptr, 0);
        _state->_pid = -1;
    }

    int child_process::wait_exit() {
        if (!_state || _state->_pid <= 0)
            throw std::runtime_error("child process is not running");
        int status{};
        if (waitpid(_state->_pid, &status, 0) != _state->_pid)
            throw std::runtime_error("could not wait for Viewer to close");
        _state->_pid = -1;
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }

    void open_file_dialog(std::string_view owner_title, const std::filesystem::path &path) {
        constexpr std::string_view picker_title = "Open React preview";
        const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
        if (!display)
            throw std::runtime_error("could not open X11 test display");
        auto *conn = display.get();
        ::Window workbench{};
        wait_until(
            [&] {
                return (workbench = find_viewable(conn, owner_title)) != None;
            },
            "Viewer was not mapped");
        press_key(conn, workbench, XK_o, ControlMask);
        ::Window picker{};
        wait_until(
            [&] {
                return (picker = find_viewable(conn, picker_title)) != None;
            },
            "picker was not mapped");
        if (path.empty()) {
            press_key(conn, picker, XK_Escape);
        } else {
            press_key(conn, picker, XK_l, ControlMask);
            const auto filename = path.filename().string();
            for (const auto ch : filename)
                press_key(conn, picker, static_cast<KeySym>(static_cast<unsigned char>(ch)));
            press_key(conn, picker, XK_Return);
        }
        wait_until(
            [&] {
                return find_viewable(conn, picker_title) == None;
            },
            "picker did not close");
    }

#ifdef ELATE_TEST_DESKTOP_PICK
    struct color_swatch_target::state {
            std::unique_ptr<Display, decltype(&XCloseDisplay)> _display{nullptr, XCloseDisplay};
            ::Window _target{};
            ::Window _child{};
    };

    color_swatch_target::color_swatch_target(elt::rect outer, gfx::color outer_color, elt::rect inner,
                                             gfx::color inner_color)
        : _state(std::make_unique<state>()) {
        _state->_display.reset(XOpenDisplay(nullptr));
        if (!_state->_display)
            throw std::runtime_error("test display");
        auto *d = _state->_display.get();
        const auto root = DefaultRootWindow(d);
        _state->_target = XCreateSimpleWindow(d, root, outer._left, outer._top, static_cast<unsigned>(outer.width()),
                                              static_cast<unsigned>(outer.height()), 0, 0, map_color(d, outer_color));
        _state->_child = XCreateSimpleWindow(d, _state->_target, inner._left, inner._top,
                                             static_cast<unsigned>(inner.width()),
                                             static_cast<unsigned>(inner.height()), 0, 0, map_color(d, inner_color));
        XSelectInput(d, _state->_target, ButtonPressMask | ButtonReleaseMask);
        XSelectInput(d, _state->_child, ButtonPressMask | ButtonReleaseMask);
        XMapWindow(d, _state->_child);
        XMapWindow(d, _state->_target);
        XSync(d, False);
    }

    color_swatch_target::~color_swatch_target() = default;

    void color_swatch_target::click(int x, int y, mouse_button button) {
        auto *d = _state->_display.get();
        const unsigned btn = button == mouse_button::left ? 1u : 3u;
        XTestFakeMotionEvent(d, DefaultScreen(d), x, y, CurrentTime);
        XTestFakeButtonEvent(d, btn, True, CurrentTime);
        XTestFakeButtonEvent(d, btn, False, CurrentTime);
        XSync(d, False);
    }

    void color_swatch_target::press_escape() {
        auto *d = _state->_display.get();
        const auto esc = XKeysymToKeycode(d, XK_Escape);
        XTestFakeKeyEvent(d, esc, True, CurrentTime);
        XTestFakeKeyEvent(d, esc, False, CurrentTime);
        XSync(d, False);
    }

    bool color_swatch_target::input_captured() const {
        auto *d = _state->_display.get();
        return XGrabPointer(d, _state->_target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                            CurrentTime) == AlreadyGrabbed;
    }

    bool color_swatch_target::click_leaked() {
        auto *d = _state->_display.get();
        XSync(d, False);
        XEvent event{};
        return XCheckMaskEvent(d, ButtonPressMask | ButtonReleaseMask, &event) != False;
    }

    void color_swatch_target::verify_fail_closed(wnd &window) {
        auto *d = _state->_display.get();
        // Simulate another application's keyboard grab: a failed second grab must
        // also release the pointer acquired in the first half of the operation.
        if (XGrabKeyboard(d, _state->_target, False, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess)
            throw std::runtime_error("setup external keyboard capture");
        if (window.pick_screen_color())
            throw std::runtime_error("should not claim to have armed");
        if (XGrabPointer(d, _state->_target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                         CurrentTime) != GrabSuccess)
            throw std::runtime_error("partial grab leaked");
        XUngrabPointer(d, CurrentTime);
        XUngrabKeyboard(d, CurrentTime);
        XSync(d, False);
        // This is a disposable Xvfb test process with an explicitly defined session type.
        setenv("XDG_SESSION_TYPE", "wayland", 1);
        const bool wayland_blocked = !window.can_pick_screen_color() && !window.pick_screen_color();
        setenv("XDG_SESSION_TYPE", "x11", 1);
        if (!wayland_blocked)
            throw std::runtime_error("XWayland is not a whole-desktop sampler");
    }

    bool color_swatch_target::capture_released() const {
        auto *d = _state->_display.get();
        if (XGrabPointer(d, _state->_target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                         CurrentTime) != GrabSuccess)
            return false;
        XUngrabPointer(d, CurrentTime);
        if (XGrabKeyboard(d, _state->_target, False, GrabModeAsync, GrabModeAsync, CurrentTime) != GrabSuccess)
            return false;
        XUngrabKeyboard(d, CurrentTime);
        XSync(d, False);
        return true;
    }

    bool color_swatch_target::received_click() {
        auto *d = _state->_display.get();
        XEvent event{};
        return XCheckMaskEvent(d, ButtonPressMask, &event) && XCheckMaskEvent(d, ButtonReleaseMask, &event);
    }
#else
    struct color_swatch_target::state {};

    color_swatch_target::color_swatch_target(elt::rect, gfx::color, elt::rect, gfx::color) {
        throw std::runtime_error("XTest is required for X11 screen_pick tests");
    }

    color_swatch_target::~color_swatch_target() = default;

    void color_swatch_target::click(int, int, mouse_button) {
        throw std::runtime_error("XTest is required for X11 screen_pick tests");
    }

    void color_swatch_target::press_escape() {
        throw std::runtime_error("XTest is required for X11 screen_pick tests");
    }

    bool color_swatch_target::input_captured() const {
        return false;
    }

    bool color_swatch_target::click_leaked() {
        return false;
    }

    void color_swatch_target::verify_fail_closed(wnd &) {
        throw std::runtime_error("XTest is required for X11 screen_pick tests");
    }

    bool color_swatch_target::capture_released() const {
        return false;
    }

    bool color_swatch_target::received_click() {
        return false;
    }
#endif

}  // namespace elt::test::desktop
