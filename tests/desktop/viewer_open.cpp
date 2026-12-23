#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        namespace fs = std::filesystem;
        using namespace std::chrono_literals;
        constexpr std::string_view viewer_title = "Elate Viewer", picker_title = "Open React preview";
        constexpr gfx::color initial{42, 112, 71}, after_cancel{131, 60, 143}, after_failure{37, 95, 158},
            recovered{162, 42, 65}, script_fill{24, 63, 76};

        struct fixture {
                fs::path _dir;
                pid_t _child = -1;

                fixture() {
                    auto pattern = (fs::temp_directory_path() / "elate-viewer-open.XXXXXX").string();
                    const auto *path = mkdtemp(pattern.data());
                    if (!path)
                        throw std::runtime_error("could not create Viewer test project");
                    _dir = path;
                }

                ~fixture() {
                    if (_child > 0) {
                        kill(_child, SIGTERM);
                        waitpid(_child, nullptr, 0);
                    }
                    std::error_code error;
                    fs::remove_all(_dir, error);
                }

                void write(std::string_view name, std::string_view data) const {
                    const auto path = _dir / name;
                    auto temporary = path;
                    temporary += ".save";
                    std::ofstream file(temporary, std::ios::binary);
                    file << data;
                    file.close();
                    if (!file)
                        throw std::runtime_error("could not save Viewer test fixture");
                    fs::rename(temporary, path);
                }

                void launch(const char *viewer) {
                    const auto entry = _dir / "01-app.jsx";
                    _child = fork();
                    if (_child == 0) {
                        execl(viewer, viewer, entry.c_str(), static_cast<const char *>(nullptr));
                        _exit(127);
                    }
                    if (_child < 0)
                        throw std::runtime_error("could not start Viewer test");
                }
        };

        void wait_for(const auto &ready, const char *error) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            do {
                if (ready())
                    return;
                std::this_thread::sleep_for(20ms);
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error(error);
        }

        Window find(Display *display, std::string_view title) {
            // A closing modal can disappear between XQueryTree and the attribute query.
            XGrabServer(display);

            struct server_lock {
                    Display *_display;

                    ~server_lock() {
                        XUngrabServer(_display);
                        XFlush(_display);
                    }
            } lock{display};

            Window root{}, parent{}, *windows{};
            unsigned count{};
            if (!XQueryTree(display, DefaultRootWindow(display), &root, &parent, &windows, &count))
                return None;
            const std::unique_ptr<Window, decltype(&XFree)> cleanup(windows, XFree);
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

        void press(Display *display, Window window, KeySym key, unsigned mods = 0) {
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

        void see(gfx::color color, const char *error) {
            wait_for(
                [&] {
                    return pixel(viewer_title, 200, 175, color);
                },
                error);
        }

        std::string jsx(std::string_view color) {
            return "<column style={{backgroundColor:\"" + std::string(color) +
                   "\",height:250}}><text>Preview</text></column>";
        }
    }  // namespace

    int run_viewer_open(const char *viewer) {
        try {
            fixture project;
            project.write("01-app.jsx", R"(
                import { render, Window } from 'elate/react';
                import { Leaf } from './leaf.jsx';
                render(<Window width={390} height={300}><Leaf/></Window>);
            )");
            const auto save_leaf = [&](std::string_view color) {
                project.write("leaf.jsx", "export function Leaf(){return " + jsx(color) + ";}");
            };
            save_leaf("#2a7047");
            project.write("02-broken.js", "const broken = ;");
            project.write("03-broken.jsx", "render(<column);");
            project.write("04-good.js", R"(
                elt.window.configure('Plain JS', 'none', 390, 300);
                const host = globalThis.__elateReactHost;
                const node = host.create('column');
                host.applyStyle(node, '', { backgroundColor: '#183f4c', height: 250 }, {});
                host.move(host.root, node);
            )");
            dpi_override dpi;
            dpi.set_dpi(96);
            const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
            if (!display)
                throw std::runtime_error("could not open X11 test display");
            project.launch(viewer);
            auto *conn = display.get();
            Window workbench{};
            wait_for(
                [&] {
                    return (workbench = find(conn, viewer_title)) != None;
                },
                "Viewer was not mapped");
            see(initial, "initial JSX did not mount");
            const auto open = [&](std::string_view filename) {
                press(conn, workbench, XK_o, ControlMask);
                Window picker{};
                wait_for(
                    [&] {
                        return (picker = find(conn, picker_title)) != None;
                    },
                    "picker was not mapped");
                if (filename.empty()) {
                    press(conn, picker, XK_Escape);
                } else {
                    press(conn, picker, XK_l, ControlMask);
                    for (const auto ch : filename)
                        press(conn, picker, static_cast<KeySym>(static_cast<unsigned char>(ch)));
                    press(conn, picker, XK_Return);
                }
                wait_for(
                    [&] {
                        return find(conn, picker_title) == None;
                    },
                    "picker did not close");
            };

            open({});
            save_leaf("#833c8f");
            see(after_cancel, "cancelling Open stopped watching the JSX dependency");

            open("02-broken.js");
            see(after_cancel, "failed ordinary JS Open discarded the prior preview");
            save_leaf("#255f9e");
            see(after_failure, "failed ordinary JS Open stopped watching the JSX dependency");

            open("03-broken.jsx");
            see(after_failure, "failed JSX Open discarded the prior preview");
            project.write("03-broken.jsx",
                          "import {render,Window} from 'elate/react';"
                          "render(<Window width={390} height={300}>" +
                              jsx("#a22a41") + "</Window>);");
            see(recovered, "fixing opened JSX did not mount the replacement");

            open("04-good.js");
            see(script_fill, "valid ordinary JS did not replace the JSX preview");
            project.write("03-broken.jsx", "import {render} from 'elate/react';render(" + jsx("#a36b25") + ");");
            std::this_thread::sleep_for(600ms);
            if (!pixel(viewer_title, 200, 175, script_fill))
                throw std::runtime_error("successful ordinary JS Open left the old JSX watcher active");
            close(viewer_title);
            int status{};
            if (waitpid(project._child, &status, 0) != project._child)
                throw std::runtime_error("could not wait for Viewer to close");
            project._child = -1;
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
                throw std::runtime_error("Viewer did not close normally");
            return 0;
        } catch (const std::exception &error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}  // namespace elt::test::desktop
