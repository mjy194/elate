#include <elt/app.hpp>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/input_router.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <stdexcept>

#include "mock_wnd_backend.hpp"
#include "suite.hpp"
#include "wnd_scene.hpp"

using namespace elt;
using namespace elt::core;
using namespace elt::runtime;
using namespace elt::test;
using namespace elt::ui;
namespace ev = elt::ui::event::wnd;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    void test_decor_hit_layout_and_paint() {
        mock_backend_scope mock;
        mock.set_default_scale(2.0f);

        uitree tree;
        const auto root_node = tree.create(make_ctrl(ctrl_kind::column));
        const auto btn_node = tree.create(make_ctrl(ctrl_kind::button));
        check(tree.insert(root_node, btn_node) && tree.set_text(btn_node, "Click"), "build control tree");

        ctrl_scene scene(tree, root_node);
        input_router input(scene);

        // System decor always hits client and has zero content top offset.
        {
            wnd sys_wnd(wnd_decor::system, {}, {300, 200});
            wnd_scene adapter(sys_wnd, scene, input, wnd_decor::system);
            check(adapter.hit({5.0f, 5.0f}) == wnd_hit::client, "system decor hits client everywhere");
            adapter.layout_current();
            const auto btn_box = adapter.control_bounds(btn_node);
            check(btn_box && btn_box->_top == 0 && btn_box->width() == 300,
                  "system decor control_bounds starts at top 0");
        }

        // Custom decor has titlebar/border hit zones and content offset below titlebar.
        {
            wnd custom_wnd(wnd_decor::custom, {}, {300, 200});
            custom_wnd.set_title("Custom");
            wnd_scene adapter(custom_wnd, scene, input, wnd_decor::custom);
            check(adapter.hit({150.0f, 16.0f}) == wnd_hit::drag, "custom titlebar middle hits drag");
            check(adapter.hit({150.0f, 100.0f}) == wnd_hit::client, "custom client area hits client");

            adapter.set_ui_scale(1.5f);
            check(adapter.ui_scale() == 1.5f, "set_ui_scale forwards to window");

            mock_recording_painter painter;
            adapter.paint(painter, {0, 0, 600, 400});
            check(!painter._fills.empty() && !painter._texts.empty(), "custom wnd_scene paints scene and frame");

            const auto btn_box = adapter.control_bounds(btn_node);
            check(btn_box && btn_box->_top >= 32, "custom decor offsets control_bounds below 32dp titlebar");
            check(!adapter.control_bounds(node_id{9999}), "unknown node_id returns nullopt");
        }
    }

    void test_frame_actions_and_input_routing() {
        mock_backend_scope mock;
        uitree tree;
        const auto root_node = tree.create(make_ctrl(ctrl_kind::column));
        const auto btn_node = tree.create(make_ctrl(ctrl_kind::button));
        check(tree.insert(root_node, btn_node) && tree.set_text(btn_node, "Go"), "build tree");

        int clicks = 0;
        auto click_sub = tree.control(btn_node)->on<core::event::ctrl::click>([&](const auto &) {
            ++clicks;
        });

        ctrl_scene scene(tree, root_node);
        input_router input(scene);

        wnd window(wnd_decor::custom, {}, {300, 200});
        auto *backend = mock.last_window();
        wnd_scene adapter(window, scene, input, wnd_decor::custom);
        adapter.layout_current();

        // On a 300x200 96-DPI custom frame, the titlebar is 32px tall with 32px-wide buttons from the right edge.
        const elt::ptf close_pt{284.0f, 16.0f};
        const elt::ptf max_pt{252.0f, 16.0f};
        const elt::ptf min_pt{220.0f, 16.0f};

        // Arm minimize, cancel before release -> no minimize.
        adapter.route(ev::ptr{ev::ptr_phase::down, min_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::cancel, min_pt, ev::btn::left});
        check(backend->_minimize_count == 0, "cancelled frame button does not fire");

        // Arm minimize, release outside -> no minimize.
        adapter.route(ev::ptr{ev::ptr_phase::down, min_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, {10.0f, 100.0f}, ev::btn::left});
        check(backend->_minimize_count == 0, "releasing outside frame button does not fire");

        // Arm and release maximize -> maximizes; repeat -> restores.
        adapter.route(ev::ptr{ev::ptr_phase::down, max_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, max_pt, ev::btn::left});
        check(backend->_maximize_count == 1 && window.state() == wnd_state::maximized, "maximize button maximizes");
        adapter.route(ev::ptr{ev::ptr_phase::down, max_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, max_pt, ev::btn::left});
        check(backend->_restore_count == 1 && window.state() == wnd_state::normal, "maximize button restores");

        // Minimize button.
        adapter.route(ev::ptr{ev::ptr_phase::down, min_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, min_pt, ev::btn::left});
        check(backend->_minimize_count == 1, "minimize button minimizes");

        // Close button triggers req_close.
        adapter.route(ev::ptr{ev::ptr_phase::down, close_pt, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, close_pt, ev::btn::left});
        check(backend->_req_close_count == 1, "close button requests close");

        // Right mouse button ignored.
        const auto btn_box = adapter.control_bounds(btn_node);
        check(btn_box.has_value(), "button bounds exist");
        const elt::ptf btn_center{static_cast<float>(btn_box->_left + 10), static_cast<float>(btn_box->_top + 10)};
        adapter.route(ev::ptr{ev::ptr_phase::down, btn_center, ev::btn::right});
        adapter.route(ev::ptr{ev::ptr_phase::up, btn_center, ev::btn::right});
        check(clicks == 0, "right click ignored by wnd_scene");

        // Left click inside button fires click event.
        adapter.route(ev::ptr{ev::ptr_phase::down, btn_center, ev::btn::left});
        adapter.route(ev::ptr{ev::ptr_phase::up, btn_center, ev::btn::left});
        check(clicks == 1, "left click activates button through wnd_scene");

        // Keyboard focus + Enter activation + leave + blur.
        adapter.route(ev::ptr_leave{});
        adapter.route(ev::focus{true});
        adapter.route(ev::key{{core::input::key_code::enter, core::input::key_phase::down}});
        check(clicks == 2, "Enter activates focused button through wnd_scene");
        adapter.route(ev::focus{false});
    }

}  // namespace

int elt::test::run_wnd_scene() {
    try {
        test_decor_hit_layout_and_paint();
        test_frame_actions_and_input_routing();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
