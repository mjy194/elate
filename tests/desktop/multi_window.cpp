#include <chrono>
#include <cmath>
#include <elt/app.hpp>
#include <elt/core/event/queue.hpp>
#include <elt/wnd.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "counter_test.hpp"
#include "driver.hpp"

namespace {
    using namespace elt;
    namespace ev = ui::event::wnd;
    namespace driver = test::desktop;

    void require(bool pass, const char *message) {
        if (!pass)
            throw std::runtime_error(message);
    }

    wnd make_watchdog(wnd &parent, std::string_view label, std::function<std::string()> detail = {},
                      std::chrono::milliseconds timeout = std::chrono::milliseconds{5000}) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        runtime::wnd_tasks tasks;
        tasks._next_task = [deadline]() -> std::optional<std::chrono::milliseconds> {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline)
                return std::chrono::milliseconds::zero();
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
            return remaining.count() > 0 ? remaining : std::chrono::milliseconds{1};
        };
        tasks._run_tasks = [name = std::string(label), info = std::move(detail)] {
            std::string message = "multi_window timeout in " + name;
            if (info)
                message += ": " + info();
            throw std::runtime_error(message);
        };
        return wnd(parent, rect{0, 0, 1, 1}, std::move(tasks));
    }

    void verify_task_batch() {
        core::event_queue queue, foreign;
        elt::app app(queue);
        require(&app.events() == &queue, "app ignored the supplied event queue");
        require(app.run() == 0, "empty app failed");
        std::optional<wnd> first, second;
        int tasks = 0;
        runtime::wnd_tasks hooks;
        hooks._next_task = [] {
            return std::chrono::milliseconds::zero();
        };
        hooks._run_tasks = [&] {
            ++tasks;
            second->close();
            first->close();
        };
        first.emplace(app, hooks);
        hooks._run_tasks = [] {
            throw std::runtime_error("closed window received an already due task");
        };
        hooks._events = &foreign;
        try {
            second.emplace(app, hooks);
            throw std::runtime_error("different queues accepted by one app");
        } catch (const std::invalid_argument &) {}
        hooks._events = &app.events();
        second.emplace(app, hooks);
        require(app.run() == 0 && tasks == 1, "closing during a task did not stop the session");
        require(app.run() == 0 && tasks == 1, "closed window was scheduled again");
    }

    void verify_shared_queue() {
        struct ready {};

        core::event_scope scope;
        elt::app app;
        auto &queue = app.events();
        std::optional<wnd> first, second;
        int deliveries = 0, first_tasks = 0, second_tasks = 0;
        auto received = scope.on<ready>([&](const auto &) {
            ++deliveries;
        });

        runtime::wnd_tasks hooks;
        hooks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
            if (!first_tasks)
                return std::chrono::milliseconds::zero();
            return std::nullopt;
        };
        hooks._run_tasks = [&] {
            ++first_tasks;
            first->req_close();
        };
        first.emplace(app, hooks);
        auto closed = first->on<ev::closed>([&](const auto &) {
            require(queue.post(scope.target(), ready{}), "shared queue rejected event after first close");
        });
        hooks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
            if (deliveries && !second_tasks)
                return std::chrono::milliseconds::zero();
            return std::nullopt;
        };
        hooks._run_tasks = [&] {
            require(deliveries == 1, "second task ran before its event");
            ++second_tasks;
            second->close();
        };
        second.emplace(app, hooks);
        require(app.run() == 0 && deliveries == 1 && first_tasks == 1 && second_tasks == 1,
                "shared event queue or window tasks failed");
    }

    void verify_dynamic_windows() {
        elt::app app;
        std::optional<wnd> first, other;
        bool replacement_polled = false;
        int tasks = 0;
        runtime::wnd_tasks hooks;
        hooks._next_task = [] {
            return std::chrono::milliseconds::zero();
        };
        hooks._run_tasks = [&] {
            // Replace another already-due window at the same address before its turn.
            other.reset();
            runtime::wnd_tasks replacement;
            replacement._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
                replacement_polled = true;
                if (tasks)
                    return std::nullopt;
                return std::chrono::milliseconds::zero();
            };
            replacement._run_tasks = [&] {
                require(replacement_polled, "replacement inherited a destroyed window's due task");
                ++tasks;
                other->req_close();  // Requires the pump to service the newly created native window.
            };
            other.emplace(app, replacement);
            first->close();
        };
        first.emplace(app, hooks);
        hooks._run_tasks = [] {
            throw std::runtime_error("destroyed window received a task");
        };
        other.emplace(app, hooks);
        require(app.run() == 0 && tasks == 1, "app did not drive the replacement window");
    }

    void verify_window_handoff() {
        elt::app app;
        wnd first(app);
        std::optional<wnd> next;
        core::subscription next_closed;
        int closed = 0;
        auto first_closed = first.on<ev::closed>([&](const auto &) {
            ++closed;
            next.emplace(app);
            next_closed = next->on<ev::closed>([&](const auto &) {
                ++closed;
            });
            next->req_close();
        });
        first.req_close();
        require(app.run() == 0 && closed == 2, "app exited during native window handoff");
    }

    void verify_run_recovery() {
        struct task_failure {};

        elt::app app;
        std::optional<wnd> window;
        int attempts = 0;
        runtime::wnd_tasks hooks;
        hooks._next_task = [] {
            return std::chrono::milliseconds::zero();
        };
        hooks._run_tasks = [&] {
            if (++attempts == 1)
                throw task_failure{};
            window->close();
        };
        window.emplace(app, hooks);
        try {
            elt::run(*window);
            throw std::runtime_error("legacy loop accepted an app window");
        } catch (const std::logic_error &) {}
        try {
            app.run();
            throw std::runtime_error("app swallowed a task exception");
        } catch (const task_failure &) {}
        require(app.run() == 0 && attempts == 2, "app lost its live window after a task exception");
    }

    void verify_embedded_lifetime() {
        elt::app app;
        std::optional<wnd> child;
        core::subscription closed;
        int notifications = 0;
        {
            wnd parent(app);
            child.emplace(parent, rect{-10, 0, 90, 100});
            closed = child->on<ev::closed>([&](const auto &) {
                ++notifications;
            });
            auto metrics = child->on<ev::metrics_changed>([&](const auto &) {
                ++notifications;
            });
            child->set_bounds({0, 0, 100, 100});
            require(!notifications, "moving an embedded window changed its client size");
            child->set_bounds({0, 0, 110, 120});
            require(notifications == 1 && child->client_sz() == szf{110, 120}, "missing embedded size change");
            try {
                elt::run(*child);
                throw std::runtime_error("embedded window ran its own UI loop");
            } catch (const std::logic_error &) {}
            child->req_close();
        }
        child->close();
        require(app.run() == 0 && notifications == 1, "orphaned child kept app alive or notified on teardown");
    }

    void verify_embedded_react() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {320, 200});
        parent.set_title("Elate Embedded Host");
        auto child = wnd::create(parent, {40, 32, 200, 130}, R"(
            elt.window.configure('Guest', 'system', 640, 480);
            const host = globalThis.__elateReactHost;
            const button = host.create('button');
            host.move(host.root, button);
            host.onClick(button, () => setTimeout(() => elt.window.configure('Updated', 'system'), 5));
        )");
        require(child.client_sz() == szf{160, 98} && child.title() == "Guest", "guest replaced parent layout");
        bool clicked = false, updated = false;
        auto frame = child.on<ev::redraw>([&](const auto &) {
            if (!clicked) {
                clicked = true;
                const auto pos = parent.to_physical({48, 40});
                driver::button(parent.title(), true, pos._x, pos._y);
                driver::button(parent.title(), false, pos._x, pos._y);
            } else if (child.title() == "Updated") {
                updated = true;
                parent.req_close();
            }
        });
        auto watchdog = make_watchdog(parent, "verify_embedded_react", [&] {
            return "clicked=" + std::to_string(clicked) + " updated=" + std::to_string(updated) +
                   " child_title=" + std::string(child.title());
        });
        child.show();
        parent.show();
        require(app.run() == 0 && updated && parent.title() == "Elate Embedded Host", "embedded React task failed");
    }

    void verify_embedded_capture_cancel() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
        parent.set_title("Elate Cancel Host");
        wnd *child_ptr{};
        int cancelled{};
        int left{};
        bool injected{};
        ui::wnd_hooks child_hooks;
        child_hooks._on_event = [&](const ui::wnd_event &event) {
            if (const auto *pointer = std::get_if<ev::ptr>(&event)) {
                if (pointer->_phase == ev::ptr_phase::down)
                    child_ptr->hide();
                else if (pointer->_phase == ev::ptr_phase::cancel) {
                    ++cancelled;
                    parent.req_close();
                }
            } else if (std::holds_alternative<ev::ptr_leave>(event))
                ++left;
        };
        wnd child(parent, rect{20, 20, 140, 100}, {}, std::move(child_hooks));
        child_ptr = &child;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected)
                return;
            injected = true;
            const auto pos = parent.to_physical({40, 40});
            driver::button(parent.title(), true, pos._x, pos._y);
        });
        auto watchdog = make_watchdog(parent, "verify_embedded_capture_cancel", [&] {
            return "injected=" + std::to_string(injected) + " cancelled=" + std::to_string(cancelled) +
                   " left=" + std::to_string(left);
        });
        child.show();
        parent.show();
        require(app.run() == 0 && injected && cancelled == 1 && left == 1,
                "hiding a captured embedded window did not route cancel and leave");
    }

    void verify_embedded_move_clears_hover() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
        parent.set_title("Elate Hover Host");
        wnd *child_ptr{};
        bool left{};
        bool injected{};
        ui::wnd_hooks hooks;
        hooks._on_event = [&](const ui::wnd_event &event) {
            if (std::holds_alternative<ev::ptr_leave>(event)) {
                left = true;
                parent.req_close();
            } else if (const auto *pointer = std::get_if<ev::ptr>(&event);
                       pointer && pointer->_phase == ev::ptr_phase::up)
                child_ptr->set_bounds({100, 20, 160, 80});
        };
        wnd child(parent, rect{20, 20, 140, 100}, {}, std::move(hooks));
        child_ptr = &child;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected)
                return;
            injected = true;
            const auto pos = parent.to_physical({40, 40});
            driver::button(parent.title(), true, pos._x, pos._y);
            driver::button(parent.title(), false, pos._x, pos._y);
        });
        auto watchdog = make_watchdog(parent, "verify_embedded_move_clears_hover", [&] {
            return "injected=" + std::to_string(injected) + " left=" + std::to_string(left);
        });
        child.show();
        parent.show();
        require(app.run() == 0 && injected && left, "moving an embedded window left its old hovered scene active");
    }

    void verify_sibling_hover_survives_hide() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
        parent.set_title("Elate Sibling Hover Host");
        int right_leaves{};
        bool injected{};
        wnd left(parent, {10, 10, 70, 70});
        wnd *right_ptr{};
        ui::wnd_hooks right_hooks;
        right_hooks._on_event = [&](const ui::wnd_event &event) {
            if (std::holds_alternative<ev::ptr_leave>(event))
                ++right_leaves;
            else if (const auto *pointer = std::get_if<ev::ptr>(&event);
                     pointer && pointer->_phase == ev::ptr_phase::up) {
                left.hide();
                right_ptr->hide();
                parent.req_close();
            }
        };
        wnd right(parent, {90, 10, 150, 70}, {}, std::move(right_hooks));
        right_ptr = &right;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected)
                return;
            injected = true;
            const auto pos = parent.to_physical({110, 30});
            driver::button(parent.title(), true, pos._x, pos._y);
            driver::button(parent.title(), false, pos._x, pos._y);
        });
        auto watchdog = make_watchdog(parent, "verify_sibling_hover_survives_hide", [&] {
            return "injected=" + std::to_string(injected) + " right_leaves=" + std::to_string(right_leaves);
        });
        left.show();
        right.show();
        parent.show();
        require(app.run() == 0 && injected && right_leaves == 1,
                "hiding a non-hovered sibling cleared the hovered sibling's leave tracking");
    }

    void verify_nested_react_window_host() {
        elt::app app;
        auto parent = wnd::create(app, R"(
            elt.window.configure('Nested Host', 'custom', 320, 200);
            elt.window.setUiScale(1.5);
            const host = globalThis.__elateReactHost;
            const window = host.create('window');
            host.setProps(window, {windowTitle: 'Nested', windowMode: 'embedded'});
            host.applyStyle(window, '', {width: 160, height: 100}, undefined);
            host.move(host.root, window);
            const button = host.create('button');
            host.setProps(button, {flat: true});
            host.applyStyle(button, '', {width: 100, height: 40}, undefined);
            host.text(button, 'Click');
            host.move(window, button);
            let clicks = 0;
            host.onClick(button, () => {
                if (++clicks === 1) {
                    host.applyStyle(window, '', {width: 0, height: 0}, undefined);
                    host.text(button, 'Collapsed');
                    setTimeout(() => {
                        host.applyStyle(window, '', {width: 160, height: 100}, undefined);
                        host.setProps(window, {windowTitle: 'Detached', windowMode: 'owned'});
                        host.text(button, 'State retained');
                        elt.window.configure('Outer Detached', 'custom', 320, 200);
                    }, 300);
                } else {
                    host.setProps(window, {windowTitle: 'Reattached', windowMode: 'embedded'});
                    host.text(button, 'State retained after attach');
                    elt.window.configure('Outer Reattached', 'custom', 320, 200);
                }
            });
        )");
        bool click_sent = false;
        bool collapsed_click_sent = false;
        bool owned_click_sent = false;
        bool changed = false;
        bool visibility_failed = false;
        int visibility_checks = 0;
        int parent_frames = 0;
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            ++parent_frames;
            if (parent.title() == "Outer Reattached") {
                changed = true;
                parent.req_close();
            } else if (parent.title() == "Outer Detached" && !owned_click_sent) {
                if (!driver::viewable("Detached")) {
                    if (++visibility_checks > 12) {
                        visibility_failed = true;
                        parent.req_close();
                    } else
                        parent.req_redraw();
                    return;
                }
                driver::button("Detached", true, 12, 12);
                driver::button("Detached", false, 12, 12);
                owned_click_sent = true;
            } else if (!click_sent && parent_frames > 1) {
                click_sent = true;
                const auto point = parent.to_physical({20, 52});
                driver::button(parent.title(), true, point._x, point._y);
                driver::button(parent.title(), false, point._x, point._y);
            } else if (!click_sent) {
                parent.req_redraw();
            } else if (click_sent && !collapsed_click_sent) {
                collapsed_click_sent = true;
                const auto point = parent.to_physical({20, 52});
                driver::button(parent.title(), true, point._x, point._y);
                driver::button(parent.title(), false, point._x, point._y);
            }
        });
        auto watchdog = make_watchdog(parent, "verify_nested_react_window_host", [&] {
            return "frames=" + std::to_string(parent_frames) + " click_sent=" + std::to_string(click_sent) +
                   " collapsed_click_sent=" + std::to_string(collapsed_click_sent) +
                   " owned_click_sent=" + std::to_string(owned_click_sent) + " changed=" + std::to_string(changed) +
                   " title=" + std::string(parent.title());
        });
        parent.show();
        const auto result = app.run();
        require(result == 0 && collapsed_click_sent && owned_click_sent && changed && !visibility_failed,
                "React Window subtree was not routed through embedded/owned presentations");
    }

    void verify_react_owned_self_removal() {
        elt::app app;
        auto parent = wnd::create(app, R"(
            elt.window.configure('Self removal host', 'none', 320, 200);
            const host = globalThis.__elateReactHost;
            const window = host.create('window');
            host.setProps(window, {windowTitle: 'Self removal owned', windowMode: 'owned'});
            host.applyStyle(window, '', {width: 160, height: 100}, undefined);
            host.move(host.root, window);
            const button = host.create('button');
            host.applyStyle(button, '', {width: 120, height: 40}, undefined);
            host.text(button, 'Remove owner');
            host.move(window, button);
            host.onClick(button, () => host.remove(host.root, window));
        )");
        bool clicked{};
        bool removed{};
        int attempts{};
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (!clicked) {
                if (driver::viewable("Self removal owned")) {
                    clicked = true;
                    driver::button("Self removal owned", true, 20, 20);
                    driver::button("Self removal owned", false, 20, 20);
                } else if (++attempts > 12)
                    parent.req_close();
                else
                    parent.req_redraw();
            } else if (!driver::viewable("Self removal owned")) {
                removed = true;
                parent.req_close();
            }
        });
        auto watchdog = make_watchdog(parent, "verify_react_owned_self_removal", [&] {
            return "clicked=" + std::to_string(clicked) + " removed=" + std::to_string(removed) +
                   " attempts=" + std::to_string(attempts) +
                   " viewable=" + std::to_string(driver::viewable("Self removal owned"));
        });
        parent.show();
        require(app.run() == 0 && clicked && removed,
                "removing an owned React Window during its input left a stale presentation");
    }

    void verify_react_owned_descendant_reparent() {
        elt::app app;
        auto parent = wnd::create(app, R"(
            elt.window.configure('Owned descendants host', 'none', 320, 200);
            const host = globalThis.__elateReactHost;
            const outer = host.create('window');
            host.setProps(outer, {windowTitle: 'Outer embedded', windowMode: 'embedded'});
            host.applyStyle(outer, '', {width: 160, height: 100}, undefined);
            host.move(host.root, outer);
            const inner = host.create('window');
            host.setProps(inner, {windowTitle: 'Inner owned', windowMode: 'owned'});
            host.applyStyle(inner, '', {width: 80, height: 60}, undefined);
            host.move(outer, inner);
            setTimeout(() => host.setProps(outer, {windowTitle: 'Outer owned', windowMode: 'owned'}), 40);
            setTimeout(() => {
                host.applyStyle(outer, '', {width: 0, height: 0}, undefined);
                host.setProps(outer, {windowTitle: 'Outer pending attach', windowMode: 'embedded'});
            }, 100);
            setTimeout(() => host.applyStyle(outer, '', {width: 160, height: 100}, undefined), 240);
        )");
        int phase{};
        bool preserved{};
        bool failed{};
        int retries{};
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (phase == 0) {
                if (driver::viewable("Outer owned"))
                    phase = 1;
                else
                    parent.req_redraw();
            } else if (phase == 1) {
                if (!driver::viewable("Outer owned")) {
                    preserved = driver::viewable("Inner owned");
                    parent.req_close();
                    phase = 2;
                } else
                    parent.req_redraw();
            }
            if (phase != 2 && ++retries > 3000) {
                failed = true;
                parent.req_close();
            }
        });
        auto watchdog = make_watchdog(parent, "verify_react_owned_descendant_reparent", [&] {
            return "phase=" + std::to_string(phase) + " preserved=" + std::to_string(preserved) +
                   " retries=" + std::to_string(retries);
        });
        parent.show();
        const auto result = app.run();
        if (result != 0 || phase != 2 || !preserved || failed)
            throw std::runtime_error(std::string("owned descendant reparent failed: phase=") + std::to_string(phase) +
                                     " preserved=" + std::to_string(preserved) + " failed=" + std::to_string(failed));
    }

    void verify_react_owned_close_request() {
        elt::app app;
        auto parent = wnd::create(app, R"(
            elt.window.configure('Close host', 'none', 320, 200);
            const host = globalThis.__elateReactHost;
            const window = host.create('window');
            host.setProps(window, {windowTitle: 'React owned close', windowMode: 'owned'});
            host.applyStyle(window, '', {width: 160, height: 100}, undefined);
            host.move(host.root, window);
        )");
        bool requested{};
        bool accepted{};
        int attempts{};
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (!requested && driver::viewable("React owned close")) {
                requested = true;
                attempts = 0;
                driver::close("React owned close");
            } else if (requested && !driver::viewable("React owned close")) {
                accepted = true;
                parent.req_close();
            } else if (++attempts > 12)
                parent.req_close();
            else
                parent.req_redraw();
        });
        auto watchdog = make_watchdog(parent, "verify_react_owned_close_request", [&] {
            return "requested=" + std::to_string(requested) + " accepted=" + std::to_string(accepted) +
                   " attempts=" + std::to_string(attempts);
        });
        parent.show();
        require(app.run() == 0 && requested && accepted, "native close request for a React owned Window was ignored");
    }

    void verify_owned_roundtrip() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, szf{320, 200});
        std::unique_ptr<wnd> child;
        int closed = 0;
        bool clicked = false;
        runtime::wnd_tasks parent_tasks;
        int phase = 0;
        parent_tasks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
            if (!phase)
                return std::chrono::milliseconds::zero();
            if (phase == 1)
                return child->title() == "Updated" ? std::chrono::milliseconds::zero() : std::chrono::milliseconds{5};
            return std::nullopt;
        };
        parent_tasks._run_tasks = [&] {
            if (!phase) {
                child->detach(parent);
                require(child->mode() == ui::wnd_mode::owned, "detach did not create an owned presentation");
                phase = 1;
            } else if (phase == 1 && child->title() == "Updated") {
                child->attach(parent, {60, 40, 220, 150});
                require(child->mode() == ui::wnd_mode::embedded, "attach did not restore embedding");
                phase = 2;
                parent.req_close();
            }
        };
        child = std::make_unique<wnd>(parent, rect{20, 20, 180, 130}, std::move(parent_tasks));
        child->set_title("Elate Owned Roundtrip");
        auto closed_subscription = child->on<ev::closed>([&](const auto &) {
            ++closed;
        });
        auto child_ptr = child->on<ev::ptr>([&](const auto &event) {
            if (child->mode() == ui::wnd_mode::owned && event._phase == ev::ptr_phase::up)
                child->set_title("Updated");
        });
        auto child_frame = child->on<ev::redraw>([&](const auto &) {
            if (child->mode() == ui::wnd_mode::owned && !clicked) {
                if (!driver::viewable(child->title())) {
                    child->req_redraw();
                    return;
                }
                clicked = true;
                const auto pos = child->to_physical({12, 12});
                driver::button(child->title(), true, pos._x, pos._y);
                driver::button(child->title(), false, pos._x, pos._y);
            }
        });
        auto watchdog = make_watchdog(parent, "verify_owned_roundtrip", [&] {
            return "phase=" + std::to_string(phase) + " clicked=" + std::to_string(clicked) +
                   " closed=" + std::to_string(closed) + " child_title=" + std::string(child->title());
        });
        child->show();
        parent.show();
        require(app.run() == 0 && clicked && phase == 2 && closed == 1,
                "owned round trip lost content, tasks or close notification");
    }

    void verify_parent_cycles_rejected() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {240, 160});
        wnd child(parent, rect{10, 10, 180, 120});
        wnd grandchild(child, rect{10, 10, 100, 80});
        try {
            child.detach(child);
            throw std::runtime_error("detach accepted the window itself as owner");
        } catch (const std::invalid_argument &) {}
        bool detach_rejected{};
        try {
            child.detach(grandchild);
        } catch (const std::invalid_argument &) {
            detach_rejected = true;
        }
        require(
            detach_rejected && child.mode() == ui::wnd_mode::embedded && grandchild.mode() == ui::wnd_mode::embedded,
            "detach accepted an owner inside the embedded subtree");
        child.detach(parent);
        try {
            child.attach(child, {0, 0, 80, 60});
            throw std::runtime_error("attach accepted the window itself as parent");
        } catch (const std::invalid_argument &) {}
        bool attach_rejected{};
        try {
            child.attach(grandchild, {0, 0, 80, 60});
        } catch (const std::invalid_argument &) {
            attach_rejected = true;
        }
        require(attach_rejected && child.mode() == ui::wnd_mode::owned && grandchild.mode() == ui::wnd_mode::embedded,
                "attach accepted a parent inside the owned subtree");
        child.attach(parent, {10, 10, 180, 120});
        require(child.mode() == ui::wnd_mode::embedded, "valid attach failed after rejecting a parent cycle");
    }

    void verify_owned_descendant_tasks() {
        elt::app app;
        wnd root(app, ui::wnd_decor::none, {}, {240, 160});
        wnd owned(root, {0, 0, 160, 120});
        owned.detach(root);
        int runs{}, closed{};
        runtime::wnd_tasks tasks;
        std::optional<wnd> leaf;
        tasks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
            if (!runs)
                return std::chrono::milliseconds::zero();
            return std::nullopt;
        };
        tasks._run_tasks = [&] {
            ++runs;
            leaf->req_close();
        };
        leaf.emplace(owned, rect{0, 0, 80, 60}, std::move(tasks));
        auto done = leaf->on<ev::closed>([&](const auto &) {
            ++closed;
            root.req_close();
        });
        root.show();
        owned.show();
        leaf->show();
        require(app.run() == 0 && runs == 1 && closed == 1, "owned window skipped or duplicated embedded tasks");
    }

    void verify_attach_during_flush() {
        // Case 1: attach an owned window during another window's redraw callback in flush().
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {240, 160});
            wnd child(parent, rect{20, 20, 140, 100});
            child.detach(parent);
            bool attached = false;
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (!attached) {
                    attached = true;
                    child.attach(parent, {20, 20, 140, 100});
                    parent.req_close();
                }
            });
            child.show();
            parent.show();
            require(app.run() == 0 && attached && child.mode() == ui::wnd_mode::embedded,
                    "attaching an owned window during redraw failed");
        }
        // Case 2: attach an owned window during another window's _paint callback in flush().
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> child;
            bool attached = false;
            runtime::wnd_tasks paint_tasks;
            paint_tasks._paint = [&](gfx::painter &, rect) {
                if (!attached) {
                    attached = true;
                    child->attach(*parent, {20, 20, 140, 100});
                    parent->req_close();
                }
            };
            parent.emplace(app, std::move(paint_tasks), ui::wnd_decor::none, ui::wnd_hooks{}, szf{240, 160});
            child.emplace(*parent, rect{20, 20, 140, 100});
            child->detach(*parent);
            child->show();
            parent->show();
            require(app.run() == 0 && attached && child->mode() == ui::wnd_mode::embedded,
                    "attaching an owned window during paint failed");
        }
    }

    void verify_attach_during_owned_event() {
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {240, 160});
        parent.set_title("Elate Reentrant Attach Parent");
        wnd child(parent, rect{20, 20, 140, 100});
        child.set_title("Elate Reentrant Attach Child");
        child.detach(parent);
        require(child.mode() == ui::wnd_mode::owned, "detach did not switch child to owned mode");

        bool sent = false;
        bool attached = false;
        auto ptr = child.on<ev::ptr>([&](const ev::ptr &event) {
            if (event._phase == ev::ptr_phase::down && !attached) {
                attached = true;
                child.attach(parent, {30, 40, 150, 120});
                parent.req_close();
            }
        });
        auto redraw = child.on<ev::redraw>([&](const auto &) {
            if (!sent && child.mode() == ui::wnd_mode::owned) {
                sent = true;
                const auto pos = child.to_physical({20, 20});
                driver::button(child.title(), true, pos._x, pos._y);
                driver::button(child.title(), false, pos._x, pos._y);
            }
        });
        auto watchdog = make_watchdog(parent, "verify_attach_during_owned_event", [&] {
            return "sent=" + std::to_string(sent) + " attached=" + std::to_string(attached);
        });
        child.show();
        parent.show();
        require(app.run() == 0 && sent && attached && child.mode() == ui::wnd_mode::embedded &&
                    child.bounds() == rect{30, 40, 150, 120},
                "attaching an owned window during its own pointer event failed");
    }

    void verify_detach_rollback() {
        driver::dpi_override dpi;
        if (!dpi.active())
            return;
        dpi.set_dpi(96);
        elt::app app;
        wnd parent(app, ui::wnd_decor::none, {}, {240, 160});
        const rect original_bounds{30, 40, 190, 140};
        wnd child(parent, original_bounds);
        require(child.mode() == ui::wnd_mode::embedded && child.bounds() == original_bounds &&
                    std::fabs(child.scale() - 1.0f) < 0.001f,
                "embedded child did not start with expected bounds and scale");

        bool threw = false;
        auto metrics = child.on<ev::metrics_changed>([](const auto &) {
            throw std::runtime_error("injected detach metrics failure");
        });
        dpi.set_dpi(192);
        try {
            child.detach(parent);
        } catch (const std::runtime_error &) {
            threw = true;
        }
        require(threw && child.mode() == ui::wnd_mode::embedded && child.bounds() == original_bounds &&
                    std::fabs(child.scale() - 1.0f) < 0.001f,
                "detach failure did not roll back embedded mode, bounds, and scale");
    }

    void verify_destroy_during_dispatch() {
        // Destroy during close_req in _hooks._on_event: must not UAF in ~reset_request or emit subscriptions.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {200, 140});
            std::optional<wnd> child;
            bool destroyed = false;
            ui::wnd_hooks hooks;
            hooks._on_event = [&](const ui::wnd_event &event) {
                if (std::holds_alternative<ev::close_req>(event)) {
                    destroyed = true;
                    child.reset();
                    parent.req_close();
                }
            };
            child.emplace(parent, rect{10, 10, 100, 80}, runtime::wnd_tasks{}, std::move(hooks));
            auto sub = child->on<ev::close_req>([](const auto &) {
                throw std::runtime_error("subscription ran after _hooks._on_event destroyed the window");
            });
            child->req_close();
            parent.show();
            require(app.run() == 0 && destroyed && !child.has_value(),
                    "destroying a window in close_req hook failed");
        }
        // Destroy during close_req in _subscriptions.emit: must not UAF in ~reset_request or post-emit checks.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {200, 140});
            std::optional<wnd> child;
            bool destroyed = false;
            child.emplace(parent, rect{10, 10, 100, 80});
            auto sub = child->on<ev::close_req>([&](const auto &) {
                destroyed = true;
                child.reset();
                parent.req_close();
            });
            child->req_close();
            parent.show();
            require(app.run() == 0 && destroyed && !child.has_value(),
                    "destroying a window in close_req subscription failed");
        }
        // Destroy during general event in _hooks._on_event: must not emit subscriptions on freed impl.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {200, 140});
            std::optional<wnd> child;
            bool destroyed = false;
            ui::wnd_hooks hooks;
            hooks._on_event = [&](const ui::wnd_event &event) {
                if (std::holds_alternative<ev::metrics_changed>(event)) {
                    destroyed = true;
                    child.reset();
                }
            };
            child.emplace(parent, rect{10, 10, 100, 80}, runtime::wnd_tasks{}, std::move(hooks));
            auto sub = child->on<ev::metrics_changed>([](const auto &) {
                throw std::runtime_error("subscription ran after event hook destroyed the window");
            });
            child->set_bounds({10, 10, 140, 100});
            require(destroyed && !child.has_value(), "destroying a window in event hook failed");
        }
    }

    void verify_destroy_during_frame_and_input() {
        // Destroy top-level window during ev::redraw in record() / flush_frame().
        {
            elt::app app;
            std::optional<wnd> window;
            bool destroyed = false;
            window.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{200, 140});
            auto redraw = window->on<ev::redraw>([&](const auto &) {
                destroyed = true;
                window.reset();
            });
            window->show();
            require(app.run() == 0 && destroyed && !window.has_value(),
                    "destroying a top-level window during redraw failed");
        }
        // Destroy top-level window during tasks._paint in record() / ~end_record / flush_frame().
        {
            elt::app app;
            std::optional<wnd> window;
            bool destroyed = false;
            runtime::wnd_tasks tasks;
            tasks._paint = [&](gfx::painter &, rect) {
                destroyed = true;
                window.reset();
            };
            window.emplace(app, std::move(tasks), ui::wnd_decor::none, ui::wnd_hooks{}, szf{200, 140});
            window->show();
            require(app.run() == 0 && destroyed && !window.has_value(),
                    "destroying a top-level window during paint failed");
        }
        // Destroy parent window during child record() inside compose().
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> first_child;
            std::optional<wnd> second_child;
            bool destroyed = false;
            bool second_redrew = false;
            parent.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{240, 160});
            first_child.emplace(*parent, rect{10, 10, 100, 80});
            second_child.emplace(*parent, rect{110, 10, 200, 80});
            auto first_redraw = first_child->on<ev::redraw>([&](const auto &) {
                destroyed = true;
                parent.reset();
            });
            auto second_redraw = second_child->on<ev::redraw>([&](const auto &) {
                second_redrew = true;
            });
            first_child->show();
            second_child->show();
            parent->show();
            require(app.run() == 0 && destroyed && !second_redrew && !parent.has_value(),
                    "destroying parent window during child compose/record failed");
        }
        // Destroy embedded child during hide() -> release_input() -> ev::ptr_leave.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
            parent.set_title("Elate Destroy Hide Leave");
            std::optional<wnd> child;
            bool destroyed = false;
            bool injected = false;
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event);
                    pointer && pointer->_phase == ev::ptr_phase::down)
                    child->hide();
                else if (std::holds_alternative<ev::ptr_leave>(event)) {
                    destroyed = true;
                    child.reset();
                    parent.req_close();
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent.to_physical({40, 40});
                driver::button(parent.title(), true, pos._x, pos._y);
            });
            child->show();
            parent.show();
            require(app.run() == 0 && injected && destroyed && !child.has_value(),
                    "destroying embedded child during hide() ptr_leave failed");
        }
        // Destroy embedded child during hide() -> release_input() -> ev::ptr{cancel}.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
            parent.set_title("Elate Destroy Hide Cancel");
            std::optional<wnd> child;
            bool destroyed = false;
            bool injected = false;
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event)) {
                    if (pointer->_phase == ev::ptr_phase::down)
                        child->hide();
                    else if (pointer->_phase == ev::ptr_phase::cancel) {
                        destroyed = true;
                        child.reset();
                        parent.req_close();
                    }
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent.to_physical({40, 40});
                driver::button(parent.title(), true, pos._x, pos._y);
            });
            child->show();
            parent.show();
            require(app.run() == 0 && injected && destroyed && !child.has_value(),
                    "destroying embedded child during hide() ptr cancel failed");
        }
        // Destroy embedded child during hide() -> release_input() -> ev::focus{false};
        // live root owner must still receive ev::focus{true}.
        {
            elt::app app;
            wnd parent(app, ui::wnd_decor::none, {}, {180, 120});
            parent.set_title("Elate Destroy Hide Focus Child");
            std::optional<wnd> child;
            bool destroyed = false;
            bool parent_refocused = false;
            bool injected = false;
            auto parent_focus = parent.on<ev::focus>([&](const ev::focus &event) {
                if (destroyed && event._focused) {
                    parent_refocused = true;
                    parent.req_close();
                }
            });
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event);
                    pointer && pointer->_phase == ev::ptr_phase::down)
                    child->hide();
                else if (const auto *focus = std::get_if<ev::focus>(&event); focus && !focus->_focused) {
                    destroyed = true;
                    child.reset();
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent.to_physical({40, 40});
                driver::button(parent.title(), true, pos._x, pos._y);
            });
            child->show();
            parent.show();
            require(app.run() == 0 && injected && destroyed && parent_refocused && !child.has_value(),
                    "destroying embedded child during hide() focus-out failed to refocus parent");
        }
        // Destroy root window during hide() -> release_input() -> ev::focus{false}.
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> child;
            bool destroyed = false;
            bool parent_refocused = false;
            bool injected = false;
            parent.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{180, 120});
            parent->set_title("Elate Destroy Hide Focus Root");
            auto parent_focus = parent->on<ev::focus>([&](const ev::focus &event) {
                if (destroyed && event._focused)
                    parent_refocused = true;
            });
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event);
                    pointer && pointer->_phase == ev::ptr_phase::down)
                    child->hide();
                else if (const auto *focus = std::get_if<ev::focus>(&event); focus && !focus->_focused) {
                    destroyed = true;
                    parent.reset();
                }
            };
            child.emplace(*parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent->to_physical({40, 40});
                driver::button(parent->title(), true, pos._x, pos._y);
            });
            child->show();
            parent->show();
            require(app.run() == 0 && injected && destroyed && !parent_refocused && !parent.has_value(),
                    "destroying root window during hide() focus-out failed");
        }
        // Destroy root window during route_input() -> ev::focus{false}.
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> child;
            bool destroyed = false;
            bool injected = false;
            parent.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{180, 120});
            parent->set_title("Elate Destroy Route Focus Out");
            auto parent_focus = parent->on<ev::focus>([&](const ev::focus &event) {
                if (injected && !event._focused) {
                    destroyed = true;
                    parent.reset();
                }
            });
            child.emplace(*parent, rect{20, 20, 140, 100});
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent->to_physical({40, 40});
                driver::button(parent->title(), true, pos._x, pos._y);
            });
            child->show();
            parent->show();
            require(app.run() == 0 && injected && destroyed && !parent.has_value(),
                    "destroying root window during route_input focus-out failed");
        }
        // Destroy root window during route_input() -> ev::focus{true}.
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> child;
            bool destroyed = false;
            bool injected = false;
            parent.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{180, 120});
            parent->set_title("Elate Destroy Route Focus In");
            child.emplace(*parent, rect{20, 20, 140, 100});
            auto child_focus = child->on<ev::focus>([&](const ev::focus &event) {
                if (event._focused) {
                    destroyed = true;
                    parent.reset();
                }
            });
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto pos = parent->to_physical({40, 40});
                driver::button(parent->title(), true, pos._x, pos._y);
            });
            child->show();
            parent->show();
            require(app.run() == 0 && injected && destroyed && !parent.has_value(),
                    "destroying root window during route_input focus-in failed");
        }
        // Destroy root window during route_input() -> ev::ptr_leave.
        {
            elt::app app;
            std::optional<wnd> parent;
            std::optional<wnd> first_child;
            std::optional<wnd> second_child;
            bool destroyed = false;
            bool injected = false;
            parent.emplace(app, ui::wnd_decor::none, ui::wnd_hooks{}, szf{220, 120});
            parent->set_title("Elate Destroy Route Leave");
            first_child.emplace(*parent, rect{10, 10, 90, 90});
            second_child.emplace(*parent, rect{110, 10, 190, 90});
            auto first_leave = first_child->on<ev::ptr_leave>([&](const auto &) {
                destroyed = true;
                parent.reset();
            });
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected)
                    return;
                injected = true;
                const auto first_pos = parent->to_physical({40, 40});
                const auto second_pos = parent->to_physical({140, 40});
                driver::button(parent->title(), true, first_pos._x, first_pos._y);
                driver::button(parent->title(), false, first_pos._x, first_pos._y);
                driver::button(parent->title(), true, second_pos._x, second_pos._y);
            });
            first_child->show();
            second_child->show();
            parent->show();
            require(app.run() == 0 && injected && destroyed && !parent.has_value(),
                    "destroying root window during route_input ptr_leave failed");
        }
    }

    void verify_embedded() {
        using core::input::key_code;
        constexpr color background{30, 40, 50}, nested{20, 180, 100}, overlay{200, 80, 40};
        const auto solid = [](color fill) {
            runtime::wnd_tasks tasks;
            tasks._paint = [fill](gfx::painter &target, rect area) {
                target.fill(area, fill);
            };
            return tasks;
        };
        elt::app app;
        wnd parent(app, solid(background), ui::wnd_decor::none, {}, {320, 200});
        parent.set_title("Elate Embedded");
        wnd child(parent, rect{20, 20, 160, 140});
        wnd grand(child, rect{40, 40, 200, 100}, solid(nested));
        wnd top(parent, rect{80, 60, 120, 100}, solid(overlay));
        require(child.mode() == ui::wnd_mode::embedded && grand.mode() == ui::wnd_mode::embedded &&
                    child.client_sz() == szf{140, 120} && grand.client_sz() == szf{160, 60},
                "embedded bounds were not local logical edges");

        std::string input, closed;
        int requests = 0, child_requests = 0;
        auto top_ptr = top.on<ev::ptr>([&](const auto &event) {
            if (event._phase == ev::ptr_phase::down)
                input += "top-down ";
        });
        auto top_key = top.on<ev::key>([&](const auto &event) {
            if (event._input._code == key_code::enter && event._input._phase == core::input::key_phase::up)
                input += "top-key ";
        });
        auto grand_ptr = grand.on<ev::ptr>([&](const auto &event) {
            const bool down = event._phase == ev::ptr_phase::down;
            if (!down && event._phase != ev::ptr_phase::up)
                return;
            const ptf expected = down ? ptf{20, 20} : ptf{180, 100};
            require(std::abs(event._pos._x - expected._x) < 1 && std::abs(event._pos._y - expected._y) < 1,
                    "nested pointer position did not account for both origins");
            input += down ? "grand-down " : "grand-up ";
        });
        auto grand_key = grand.on<ev::key>([&](const auto &event) {
            if (event._input._code == key_code::enter && event._input._phase == core::input::key_phase::up)
                input += "grand-key ";
        });
        auto top_done = top.on<ev::closed>([&](const auto &) {
            closed += 'T';
        });
        auto grand_done = grand.on<ev::closed>([&](const auto &) {
            closed += 'G';
        });
        auto child_done = child.on<ev::closed>([&](const auto &) {
            closed += 'C';
        });
        auto parent_done = parent.on<ev::closed>([&](const auto &) {
            closed += 'P';
        });

        const auto pixel = [&](ptf pos, color expected) {
            const auto px = parent.to_physical(pos);
            return driver::pixel(parent.title(), px._x, px._y, expected);
        };
        auto child_policy = child.on<ev::close_req>([&](const auto &) {
            ++child_requests;  // Refuse; the next frame must still include the subtree.
            parent.req_redraw();
        });
        auto policy = parent.on<ev::close_req>([&](const auto &) {
            if (++requests == 1) {
                require(input == "top-down top-key " && pixel({100, 80}, overlay),
                        "later sibling did not win paint and input");
                input.clear();
                top.close();
                child.set_bounds({40, 20, 180, 140});
                child.req_close();
                require(!child_requests, "embedded close request was synchronous");
                return;
            }
            require(closed == "T" && input == "grand-down grand-up grand-key ",
                    "embedded capture, focus or close refusal failed");
            require(pixel({100, 80}, nested) && pixel({170, 80}, nested) && pixel({200, 80}, background),
                    "nested paint did not move or clip to the parent client");
            parent.close();
        });
        int batches = 0;
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (batches != child_requests || batches >= 2)
                return;
            const bool drag = ++batches == 2;
            const auto press = parent.to_physical({100, 80});
            const auto release = drag ? parent.to_physical({260, 160}) : press;
            driver::button(parent.title(), true, press._x, press._y);
            driver::button(parent.title(), false, release._x, release._y);
            driver::key(parent.title(), key_code::enter, true);
            driver::key(parent.title(), key_code::enter, false);
            if (drag) {
                // Inside the grandchild's bounds but clipped by its parent. Capture must have ended.
                const auto clipped = parent.to_physical({200, 80});
                driver::button(parent.title(), true, clipped._x, clipped._y);
                driver::button(parent.title(), false, clipped._x, clipped._y);
            }
            driver::close(parent.title());  // Native queue barrier after each input batch.
        });
        auto watchdog = make_watchdog(parent, "verify_embedded", [&] {
            return "batches=" + std::to_string(batches) + " requests=" + std::to_string(requests) +
                   " child_requests=" + std::to_string(child_requests) + " input=" + input + " closed=" + closed;
        });
        child.show();
        grand.show();
        top.show();
        parent.show();
        require(app.run() == 0 && requests == 2 && child_requests == 1 && closed == "TGCP",
                "parent close did not notify descendants exactly once before their parent");
    }
}  // namespace

int test_multi_window() {
    verify_task_batch();
    verify_shared_queue();
    verify_dynamic_windows();
    verify_window_handoff();
    verify_run_recovery();
    verify_embedded_lifetime();
    verify_embedded_capture_cancel();
    verify_embedded_move_clears_hover();
    verify_sibling_hover_survives_hide();
    verify_embedded();
    verify_embedded_react();
    verify_nested_react_window_host();
    verify_react_owned_self_removal();
    verify_react_owned_descendant_reparent();
    verify_react_owned_close_request();
    verify_owned_roundtrip();
    verify_parent_cycles_rejected();
    verify_owned_descendant_tasks();
    verify_attach_during_flush();
    verify_attach_during_owned_event();
    verify_detach_rollback();
    verify_destroy_during_dispatch();
    verify_destroy_during_frame_and_input();

    elt::app app;
    auto first = wnd::create(app, "elt.window.configure('Elate First', 'none', 320, 200)");
    auto second = wnd::create(app, R"(
        elt.window.configure('Elate Second', 'none', 320, 200);
        const host = globalThis.__elateReactHost;
        const col = host.create('column');
        const btn = host.create('button');
        host.move(host.root, col);
        host.move(col, btn);
        host.onClick(btn, () => {
            host.text(btn, 'Clicked');
            elt.window.configure('Elate Clicked', 'none', 320, 200);
        });
    )");

    int requests = 0, first_closed = 0, second_closed = 0;
    bool closing = false, clicked = false;
    auto first_frame = first.on<ev::redraw>([&](const auto &) {
        if (requests == 1)
            first.req_close();
    });
    auto policy = first.on<ev::close_req>([&](const auto &) {
        if (++requests == 1)
            first.req_redraw();
        else
            first.close();
    });
    auto first_done = first.on<ev::closed>([&](const auto &) {
        ++first_closed;
        require(requests == 2 && second.title() == "Elate Second", "wrong close order or window routing");
        const auto pos = second.to_physical({24, 24});
        driver::button(second.title(), true, pos._x, pos._y);
        driver::button(second.title(), false, pos._x, pos._y);
    });
    auto second_frame = second.on<ev::redraw>([&](const auto &) {
        if (!closing) {
            closing = true;
            driver::close(first.title());
        } else if (!clicked && second.title() == "Elate Clicked") {
            clicked = true;
            second.req_close();
        }
    });
    auto second_done = second.on<ev::closed>([&](const auto &) {
        ++second_closed;
    });
    auto watchdog = make_watchdog(second, "test_multi_window", [&] {
        return "requests=" + std::to_string(requests) + " closing=" + std::to_string(closing) +
               " clicked=" + std::to_string(clicked) + " first_closed=" + std::to_string(first_closed) +
               " second_closed=" + std::to_string(second_closed) + " second_title=" + std::string(second.title());
    });
    first.show();
    second.show();
    require(app.run() == 0 && clicked && first_closed == 1 && second_closed == 1,
            "app did not drive both windows through their final frames and close notifications");
    return 0;
}
