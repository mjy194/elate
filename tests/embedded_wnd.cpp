#include <elt/app.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <stdexcept>
#include <vector>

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

    template <class err_t>
    void check_throws(auto &&fn, const char *message) {
        try {
            fn();
        } catch (const err_t &) {
            return;
        }
        throw std::runtime_error(message);
    }

    void test_bounds_and_mode_validation() {
        mock_backend_scope mock;
        elt::app app;
        wnd root(app, wnd_decor::system, {}, {400, 300});
        check(root.mode() == wnd_mode::top_level, "root must be top_level");

        check_throws<std::invalid_argument>(
            [&] {
                wnd bad(root, {10, 10, 10, 50});
            },
            "zero-width embedded window must throw");
        check_throws<std::invalid_argument>(
            [&] {
                wnd bad(root, {0, 0, 16384, 20});
            },
            "oversized embedded window must throw");
        check_throws<std::logic_error>(
            [&] {
                root.set_bounds({0, 0, 100, 100});
            },
            "set_bounds on top_level window must throw");
        check_throws<std::logic_error>(
            [&] {
                root.hide();
            },
            "hide on top_level window must throw");

        wnd child(root, {10, 20, 110, 80});
        check(child.mode() == wnd_mode::embedded && child.bounds() == elt::rect{10, 20, 110, 80},
              "embedded child mode and initial bounds");
        check(child.client_sz() == elt::szf{100.0f, 60.0f}, "embedded client_sz matches bounds");

        int metrics_count = 0;
        auto sub = child.on<ev::metrics_changed>([&](const auto &) {
            ++metrics_count;
        });
        child.set_bounds({20, 30, 120, 90});  // Moved, same size -> no metrics_changed.
        check(metrics_count == 0 && child.bounds() == elt::rect{20, 30, 120, 90},
              "moving embedded child without resize does not emit metrics_changed");
        child.set_bounds({20, 30, 140, 100});  // Resized -> emits metrics_changed.
        check(metrics_count == 1 && child.client_sz() == elt::szf{120.0f, 70.0f},
              "resizing embedded child emits metrics_changed");

        root.close();
        check_throws<std::logic_error>(
            [&] {
                wnd late(root, {0, 0, 50, 50});
            },
            "embedding into closed parent must throw");
    }

    void test_detach_attach_and_rollback() {
        mock_backend_scope mock;
        elt::app app;
        wnd root(app, wnd_decor::system, {}, {400, 300});
        auto *root_backend = mock.last_window();
        check(root_backend != nullptr, "root backend created");

        wnd child(root, {10, 20, 130, 100});
        child.set_title("Tool");
        child.show();

        // Rollback when backend creation fails during detach.
        mock.fail_next_create(true);
        check_throws<std::runtime_error>(
            [&] {
                child.detach(root, wnd_decor::custom);
            },
            "simulated backend failure must propagate");
        check(child.mode() == wnd_mode::embedded && child.bounds() == elt::rect{10, 20, 130, 100},
              "failed detach must roll back to embedded state and original bounds");

        // Detach into owned window with a different DPI scale.
        int metrics = 0;
        auto sub = child.on<ev::metrics_changed>([&](const auto &) {
            ++metrics;
        });
        mock.set_default_scale(2.0f);
        child.detach(root, wnd_decor::custom);
        auto *child_backend = mock.last_window();
        check(child.mode() == wnd_mode::owned && child_backend && child_backend != root_backend,
              "detach promotes embedded window to owned with its own backend");
        check(child_backend->_owner == root_backend && child_backend->_title == "Tool" && child_backend->_shown,
              "detached window inherits owner hint, title, and shown state");
        check(metrics == 1 && child.scale() == 2.0f, "detach to different DPI emits metrics_changed");

        // Error guards on owned window.
        check_throws<std::logic_error>(
            [&] {
                child.detach(root);
            },
            "detaching already-owned window must throw");
        check_throws<std::invalid_argument>(
            [&] {
                child.attach(child, {0, 0, 50, 50});
            },
            "attaching window into its own subtree must throw");

        // Attach back to root with new bounds (and back to scale 1.0).
        child.attach(root, {5, 5, 105, 65});
        check(child.mode() == wnd_mode::embedded && child.bounds() == elt::rect{5, 5, 105, 65},
              "attach restores embedded mode and new bounds");
        check(child_backend->_released && metrics == 2 && child.scale() == 1.0f,
              "attach releases backend and emits metrics_changed on size/DPI change");

        root.close();
    }

    void test_dpi_routing_and_composition() {
        mock_backend_scope mock;
        mock.set_default_scale(2.0f);
        elt::app app;

        bool child_painted = false;
        runtime::wnd_tasks root_tasks;
        root_tasks._paint = [](gfx::painter &p, elt::rect area) {
            p.fill(area, {240, 240, 240, 255});
        };
        wnd root(app, std::move(root_tasks), wnd_decor::system, {}, {200, 150});
        auto *root_backend = mock.last_window();
        root.show();

        runtime::wnd_tasks child_tasks;
        child_tasks._paint = [&](gfx::painter &p, elt::rect area) {
            child_painted = true;
            p.fill(area, {10, 20, 30, 255});
        };
        wnd child(root, {20, 30, 120, 90}, std::move(child_tasks));
        child.show();

        int child_downs = 0, child_ups = 0, child_cancels = 0, child_leaves = 0, child_wheels = 0;
        int child_focus_in = 0, child_focus_out = 0, child_keys = 0, child_metrics = 0;
        elt::ptf last_child_pos{};
        auto s1 = child.on<ev::ptr>([&](const ev::ptr &p) {
            last_child_pos = p._pos;
            if (p._phase == ev::ptr_phase::down)
                ++child_downs;
            else if (p._phase == ev::ptr_phase::up)
                ++child_ups;
            else if (p._phase == ev::ptr_phase::cancel)
                ++child_cancels;
        });
        auto s2 = child.on<ev::ptr_leave>([&](const auto &) {
            ++child_leaves;
        });
        auto s3 = child.on<ev::wheel>([&](const auto &) {
            ++child_wheels;
        });
        auto s4 = child.on<ev::focus>([&](const ev::focus &f) {
            if (f._focused)
                ++child_focus_in;
            else
                ++child_focus_out;
        });
        auto s5 = child.on<ev::key>([&](const auto &) {
            ++child_keys;
        });
        auto s6 = child.on<ev::metrics_changed>([&](const auto &) {
            ++child_metrics;
        });

        // Pointer down inside embedded child at logical (30, 45) -> child-local (10, 15).
        root_backend->dispatch_event(ev::ptr{ev::ptr_phase::down, {30.0f, 45.0f}, ev::btn::left});
        check(child_downs == 1 && child_focus_in == 1 && last_child_pos._x == 10.0f && last_child_pos._y == 15.0f,
              "pointer down routes to embedded child in local logical coordinates and transfers focus");

        // Key event routes to focused embedded child.
        root_backend->dispatch_event(ev::key{{core::input::key_code::enter, core::input::key_phase::down}});
        check(child_keys == 1, "key event routes to focused embedded child");

        // Wheel over child routes to child.
        root_backend->dispatch_event(ev::wheel{{40.0f, 50.0f}, 1.0f});
        check(child_wheels == 1, "wheel event routes to hovered embedded child");

        // Hiding captured child cancels pointer, clears hover, and returns focus to root.
        child.hide();
        check(child_cancels == 1 && child_leaves == 1 && child_focus_out == 1,
              "hiding captured child cancels pointer, sends leave, and blurs");

        // Matching up after hide is swallowed by root.
        root_backend->dispatch_event(ev::ptr{ev::ptr_phase::up, {30.0f, 45.0f}, ev::btn::left});
        check(child_ups == 0, "swallowed release after cancel must not reach hidden child");

        // Show child again and propagate DPI change from root.
        child.show();
        root_backend->set_scale(1.5f, true);
        check(child.scale() == 1.5f && child_metrics == 1, "parent DPI change propagates to embedded child");

        // Run app loop for one frame composition, then close root and verify cascade.
        int child_closed = 0;
        auto s7 = child.on<ev::closed>([&](const auto &) {
            ++child_closed;
        });
        mock.set_on_wait([&] {
            root.close();
        });
        check(app.run() == 0, "app::run exits cleanly");
        check(child_painted && root_backend->_present_count >= 1, "embedded child composed into root frame");
        check(child_closed == 1, "closing root cascades closed event to embedded child");
    }

}  // namespace

int elt::test::run_embedded_wnd() {
    try {
        test_bounds_and_mode_validation();
        test_detach_attach_and_rollback();
        test_dpi_routing_and_composition();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
