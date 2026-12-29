#include <elt/app.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <stdexcept>
#include <string>

#include "mock_wnd_backend.hpp"
#include "suite.hpp"

using namespace elt;
using namespace elt::test;
using namespace elt::ui;
namespace ev = elt::ui::event::wnd;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    void test_root_window_and_ui_scale() {
        mock_backend_scope mock;
        elt::app app;
        auto window = wnd::create(app, R"(
            elt.window.configure('Headless React Root', 'custom', 360, 220);
            const host = globalThis.__elateReactHost;
            const col = host.create('column');
            const btn = host.create('button');
            host.text(btn, 'Scale');
            host.move(host.root, col);
            host.move(col, btn);
            host.onClick(btn, () => {
                elt.window.configure('Headless React Clicked', 'custom', 360, 220);
                elt.window.setUiScale(1.5);
            });
        )");
        auto *root_backend = mock.last_window();
        check(root_backend != nullptr, "mock backend created for react window");
        check(window.title() == "Headless React Root" && root_backend->_decor == wnd_decor::custom &&
                  root_backend->_size == elt::szf{360.0f, 220.0f},
              "react window applies initial title, decor, and client size");
        check(root_backend->query_hit({180.0f, 16.0f}) == wnd_hit::drag,
              "custom react window routes hit testing through wnd_scene");

        int step = 0;
        mock.set_on_wait([&] {
            if (step == 0) {
                ++step;
                // Click the button below the 32dp custom titlebar.
                root_backend->queue_event(ev::ptr{ev::ptr_phase::down, {40.0f, 48.0f}, ev::btn::left});
                root_backend->queue_event(ev::ptr{ev::ptr_phase::up, {40.0f, 48.0f}, ev::btn::left});
            } else {
                window.close();
            }
        });
        window.show();
        check(app.run() == 0, "app::run exits cleanly");
        check(window.title() == "Headless React Clicked" && window.ui_scale() == 1.5f,
              "button click updated window title and ui_scale");
    }

    void test_child_window_reconciliation_and_close() {
        mock_backend_scope mock;
        elt::app app;
        auto parent = wnd::create(app, R"(
            elt.window.configure('Parent Host', 'none', 320, 240);
            const host = globalThis.__elateReactHost;
            const child = host.create('window');
            host.setProps(child, {windowTitle: 'Embedded Child', windowMode: 'embedded'});
            host.applyStyle(child, '', {width: 160, height: 100}, undefined);
            host.move(host.root, child);
            const btn = host.create('button');
            host.text(btn, 'Detach');
            host.move(child, btn);
            let phase = 0;
            host.onClick(btn, () => {
                if (phase === 0) {
                    phase = 1;
                    host.setProps(child, {windowTitle: 'Owned Child', windowMode: 'owned'});
                } else if (phase === 1) {
                    phase = 2;
                    host.setProps(child, {windowTitle: 'Reattached Child', windowMode: 'embedded'});
                } else {
                    host.remove(host.root, child);
                }
            });
        )");
        auto *parent_backend = mock.last_window();
        check(parent_backend != nullptr, "parent backend created");

        int step = 0;
        bool saw_owned = false;
        bool saw_reattached = false;
        mock.set_on_wait([&] {
            if (step == 0) {
                // Embedded child was synced on first paint/task; click inside it to detach to owned.
                ++step;
                parent_backend->queue_event(ev::ptr{ev::ptr_phase::down, {20.0f, 20.0f}, ev::btn::left});
                parent_backend->queue_event(ev::ptr{ev::ptr_phase::up, {20.0f, 20.0f}, ev::btn::left});
            } else if (step == 1) {
                ++step;
                if (mock.live_windows().size() == 2 && mock.live_windows()[1]->_title == "Owned Child") {
                    saw_owned = true;
                    auto *owned = mock.live_windows()[1];
                    owned->queue_event(ev::ptr{ev::ptr_phase::down, {20.0f, 20.0f}, ev::btn::left});
                    owned->queue_event(ev::ptr{ev::ptr_phase::up, {20.0f, 20.0f}, ev::btn::left});
                } else
                    parent.close();
            } else if (step == 2) {
                ++step;
                if (mock.live_windows().size() == 1) {
                    saw_reattached = true;
                    parent_backend->queue_event(ev::ptr{ev::ptr_phase::down, {20.0f, 20.0f}, ev::btn::left});
                    parent_backend->queue_event(ev::ptr{ev::ptr_phase::up, {20.0f, 20.0f}, ev::btn::left});
                } else
                    parent.close();
            } else {
                parent.close();
            }
        });
        parent.show();
        check(app.run() == 0, "multi-window react session exited cleanly");
        check(saw_owned, "child window detached to owned backend");
        check(saw_reattached, "owned child window reattached back to embedded");
    }

    void test_embedded_guest_react_window() {
        mock_backend_scope mock;
        elt::app app;
        wnd host_wnd(app, wnd_decor::system, {}, {300, 200});
        auto guest = wnd::create(host_wnd, {10, 10, 190, 110}, R"(
            elt.window.configure('Guest React', 'custom', 400, 400);
            const host = globalThis.__elateReactHost;
            const label = host.create('text');
            host.text(label, 'Hello Guest');
            host.move(host.root, label);
        )");
        check(guest.mode() == wnd_mode::embedded && guest.title() == "Guest React",
              "embedded react guest mounts in embedded mode with its title");
        mock.set_on_wait([&] {
            host_wnd.close();
        });
        guest.show();
        host_wnd.show();
        check(app.run() == 0, "host with embedded react guest exits cleanly");
    }

}  // namespace

int elt::test::run_react_desktop() {
    try {
        test_root_window_and_ui_scale();
        test_child_window_reconciliation_and_close();
        test_embedded_guest_react_window();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
