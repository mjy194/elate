#include <chrono>
#include <cmath>
#include <elt/app.hpp>
#include <elt/core/event/queue.hpp>
#include <elt/wnd.hpp>
#include <functional>
#include <iostream>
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

    void log_stage(std::string_view test_name, std::string_view stage, std::string_view detail = {}) {
        std::cerr << "[multi_window][" << test_name << "] " << stage;
        if (!detail.empty())
            std::cerr << " (" << detail << ')';
        std::cerr << std::endl;
    }

    class phase_driver {
        public:
            phase_driver(wnd &owner, std::string_view test_name, std::string_view initial_stage,
                         std::function<std::string()> detail = {}, std::function<void()> on_tick = {},
                         std::chrono::milliseconds timeout = std::chrono::milliseconds{5000},
                         std::chrono::milliseconds poll_interval = std::chrono::milliseconds{15})
                : _test_name(test_name),
                  _stage(initial_stage),
                  _detail(std::move(detail)),
                  _on_tick(on_tick ? std::move(on_tick) : std::function<void()>([&owner] {
                               owner.req_redraw();
                           })),
                  _deadline(std::chrono::steady_clock::now() + timeout),
                  _next_poll(std::chrono::steady_clock::now() + poll_interval),
                  _poll_interval(poll_interval) {
                log_stage(_test_name, _stage);
                runtime::wnd_tasks tasks;
                tasks._next_task = [this]() -> std::optional<std::chrono::milliseconds> {
                    const auto now = std::chrono::steady_clock::now();
                    if (now >= _deadline)
                        return std::chrono::milliseconds::zero();
                    auto target = _deadline;
                    if (_poll_interval.count() > 0 && _next_poll < target)
                        target = _next_poll;
                    if (now >= target)
                        return std::chrono::milliseconds::zero();
                    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(target - now);
                    return remaining.count() > 0 ? remaining : std::chrono::milliseconds{1};
                };
                tasks._run_tasks = [this] {
                    const auto now = std::chrono::steady_clock::now();
                    if (now >= _deadline) {
                        std::string message = "multi_window timeout in " + _test_name + " at stage '" + _stage + "'";
                        if (_detail)
                            message += ": " + _detail();
                        log_stage(_test_name, "timeout", message);
                        throw std::runtime_error(message);
                    }
                    if (_poll_interval.count() > 0 && now >= _next_poll) {
                        _next_poll = now + _poll_interval;
                        if (_on_tick)
                            _on_tick();
                    }
                };
                _host.emplace(owner, rect{0, 0, 1, 1}, std::move(tasks));
            }

            phase_driver(const phase_driver &) = delete;
            phase_driver &operator=(const phase_driver &) = delete;

            void set_stage(std::string_view stage, std::string_view detail = {}) {
                if (_stage == stage && detail.empty())
                    return;
                _stage = stage;
                if (_poll_interval.count() > 0)
                    _next_poll = std::chrono::steady_clock::now() + _poll_interval;
                log_stage(_test_name, _stage, detail);
            }

            [[nodiscard]] std::string_view stage() const noexcept {
                return _stage;
            }

        private:
            std::string _test_name;
            std::string _stage;
            std::function<std::string()> _detail;
            std::function<void()> _on_tick;
            std::chrono::steady_clock::time_point _deadline;
            std::chrono::steady_clock::time_point _next_poll;
            std::chrono::milliseconds _poll_interval;
            std::optional<wnd> _host;
    };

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
        phase_driver watchdog(
            parent, "embedded_react", "wait_parent_viewable",
            [&] {
                return "clicked=" + std::to_string(clicked) + " updated=" + std::to_string(updated) +
                       " viewable=" + std::to_string(driver::viewable(parent.title())) +
                       " child_title=" + std::string(child.title());
            },
            [&] {
                child.req_redraw();
            });
        auto frame = child.on<ev::redraw>([&](const auto &) {
            if (!clicked) {
                if (!driver::viewable(parent.title()))
                    return;
                clicked = true;
                watchdog.set_stage("wait_child_updated");
                const auto pos = parent.to_physical({48, 40});
                driver::button(parent.title(), true, pos._x, pos._y);
                driver::button(parent.title(), false, pos._x, pos._y);
            } else if (!updated && child.title() == "Updated") {
                updated = true;
                watchdog.set_stage("closing");
                parent.req_close();
            }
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
        phase_driver watchdog(parent, "embedded_capture_cancel", "wait_parent_viewable", [&] {
            return "injected=" + std::to_string(injected) + " cancelled=" + std::to_string(cancelled) +
                   " left=" + std::to_string(left) + " viewable=" + std::to_string(driver::viewable(parent.title()));
        });
        ui::wnd_hooks child_hooks;
        child_hooks._on_event = [&](const ui::wnd_event &event) {
            if (const auto *pointer = std::get_if<ev::ptr>(&event)) {
                if (pointer->_phase == ev::ptr_phase::down) {
                    watchdog.set_stage("hiding_captured_child");
                    child_ptr->hide();
                } else if (pointer->_phase == ev::ptr_phase::cancel) {
                    ++cancelled;
                    watchdog.set_stage("cancel_received");
                    parent.req_close();
                }
            } else if (std::holds_alternative<ev::ptr_leave>(event))
                ++left;
        };
        wnd child(parent, rect{20, 20, 140, 100}, {}, std::move(child_hooks));
        child_ptr = &child;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected || !driver::viewable(parent.title()))
                return;
            injected = true;
            watchdog.set_stage("button_down_sent");
            const auto pos = parent.to_physical({40, 40});
            driver::button(parent.title(), true, pos._x, pos._y);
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
        phase_driver watchdog(parent, "embedded_move_clears_hover", "wait_parent_viewable", [&] {
            return "injected=" + std::to_string(injected) + " left=" + std::to_string(left) +
                   " viewable=" + std::to_string(driver::viewable(parent.title()));
        });
        ui::wnd_hooks hooks;
        hooks._on_event = [&](const ui::wnd_event &event) {
            if (std::holds_alternative<ev::ptr_leave>(event)) {
                left = true;
                watchdog.set_stage("leave_received");
                parent.req_close();
            } else if (const auto *pointer = std::get_if<ev::ptr>(&event);
                       pointer && pointer->_phase == ev::ptr_phase::up) {
                watchdog.set_stage("moving_child");
                child_ptr->set_bounds({100, 20, 160, 80});
            }
        };
        wnd child(parent, rect{20, 20, 140, 100}, {}, std::move(hooks));
        child_ptr = &child;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected || !driver::viewable(parent.title()))
                return;
            injected = true;
            watchdog.set_stage("click_sent");
            const auto pos = parent.to_physical({40, 40});
            driver::button(parent.title(), true, pos._x, pos._y);
            driver::button(parent.title(), false, pos._x, pos._y);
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
        phase_driver watchdog(parent, "sibling_hover_survives_hide", "wait_parent_viewable", [&] {
            return "injected=" + std::to_string(injected) + " right_leaves=" + std::to_string(right_leaves) +
                   " viewable=" + std::to_string(driver::viewable(parent.title()));
        });
        wnd left(parent, {10, 10, 70, 70});
        wnd *right_ptr{};
        ui::wnd_hooks right_hooks;
        right_hooks._on_event = [&](const ui::wnd_event &event) {
            if (std::holds_alternative<ev::ptr_leave>(event))
                ++right_leaves;
            else if (const auto *pointer = std::get_if<ev::ptr>(&event);
                     pointer && pointer->_phase == ev::ptr_phase::up) {
                watchdog.set_stage("hiding_siblings");
                left.hide();
                right_ptr->hide();
                parent.req_close();
            }
        };
        wnd right(parent, {90, 10, 150, 70}, {}, std::move(right_hooks));
        right_ptr = &right;
        auto redraw = parent.on<ev::redraw>([&](const auto &) {
            if (injected || !driver::viewable(parent.title()))
                return;
            injected = true;
            watchdog.set_stage("click_sent");
            const auto pos = parent.to_physical({110, 30});
            driver::button(parent.title(), true, pos._x, pos._y);
            driver::button(parent.title(), false, pos._x, pos._y);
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
        int parent_frames = 0;
        std::chrono::steady_clock::time_point collapsed_click_earliest{};
        phase_driver watchdog(parent, "nested_react_window_host", "wait_initial_ready", [&] {
            return "frames=" + std::to_string(parent_frames) + " click_sent=" + std::to_string(click_sent) +
                   " collapsed_click_sent=" + std::to_string(collapsed_click_sent) +
                   " owned_click_sent=" + std::to_string(owned_click_sent) + " changed=" + std::to_string(changed) +
                   " parent_viewable=" + std::to_string(driver::viewable(parent.title())) +
                   " detached_viewable=" + std::to_string(driver::viewable("Detached")) +
                   " title=" + std::string(parent.title());
        });
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            ++parent_frames;
            if (parent.title() == "Outer Reattached") {
                if (!changed) {
                    changed = true;
                    watchdog.set_stage("reattached_closing");
                    parent.req_close();
                }
                return;
            }
            if (parent.title() == "Outer Detached") {
                if (!owned_click_sent) {
                    watchdog.set_stage("wait_detached_viewable");
                    if (!driver::viewable("Detached"))
                        return;
                    owned_click_sent = true;
                    watchdog.set_stage("wait_outer_reattached");
                    driver::button("Detached", true, 12, 12);
                    driver::button("Detached", false, 12, 12);
                }
                return;
            }
            if (!click_sent) {
                if (parent_frames < 2) {
                    parent.req_redraw();
                    return;
                }
                if (!driver::viewable(parent.title()))
                    return;
                click_sent = true;
                collapsed_click_earliest = std::chrono::steady_clock::now() + std::chrono::milliseconds{25};
                watchdog.set_stage("wait_collapsed_click");
                const auto point = parent.to_physical({20, 52});
                driver::button(parent.title(), true, point._x, point._y);
                driver::button(parent.title(), false, point._x, point._y);
                return;
            }
            if (!collapsed_click_sent) {
                if (std::chrono::steady_clock::now() < collapsed_click_earliest)
                    return;
                collapsed_click_sent = true;
                watchdog.set_stage("wait_outer_detached");
                const auto point = parent.to_physical({20, 52});
                driver::button(parent.title(), true, point._x, point._y);
                driver::button(parent.title(), false, point._x, point._y);
            }
        });
        parent.show();
        const auto result = app.run();
        require(result == 0 && collapsed_click_sent && owned_click_sent && changed,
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
        phase_driver watchdog(parent, "react_owned_self_removal", "wait_owned_viewable", [&] {
            return "clicked=" + std::to_string(clicked) + " removed=" + std::to_string(removed) +
                   " viewable=" + std::to_string(driver::viewable("Self removal owned"));
        });
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (!clicked) {
                if (!driver::viewable("Self removal owned"))
                    return;
                clicked = true;
                watchdog.set_stage("wait_owned_removed");
                driver::button("Self removal owned", true, 20, 20);
                driver::button("Self removal owned", false, 20, 20);
            } else if (!removed && !driver::viewable("Self removal owned")) {
                removed = true;
                watchdog.set_stage("removed_closing");
                parent.req_close();
            }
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
        phase_driver watchdog(parent, "react_owned_descendant_reparent", "wait_outer_owned", [&] {
            return "phase=" + std::to_string(phase) + " preserved=" + std::to_string(preserved) +
                   " outer_viewable=" + std::to_string(driver::viewable("Outer owned")) +
                   " inner_viewable=" + std::to_string(driver::viewable("Inner owned"));
        });
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (phase == 0) {
                if (driver::viewable("Outer owned")) {
                    phase = 1;
                    watchdog.set_stage("wait_outer_reattached");
                }
            } else if (phase == 1) {
                if (!driver::viewable("Outer owned")) {
                    preserved = driver::viewable("Inner owned");
                    phase = 2;
                    watchdog.set_stage("closing");
                    parent.req_close();
                }
            }
        });
        parent.show();
        const auto result = app.run();
        if (result != 0 || phase != 2 || !preserved)
            throw std::runtime_error(std::string("owned descendant reparent failed: phase=") + std::to_string(phase) +
                                     " preserved=" + std::to_string(preserved));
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
        phase_driver watchdog(parent, "react_owned_close_request", "wait_owned_viewable", [&] {
            return "requested=" + std::to_string(requested) + " accepted=" + std::to_string(accepted) +
                   " viewable=" + std::to_string(driver::viewable("React owned close"));
        });
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (!requested) {
                if (!driver::viewable("React owned close"))
                    return;
                requested = true;
                watchdog.set_stage("wait_owned_closed");
                driver::close("React owned close");
            } else if (!accepted && !driver::viewable("React owned close")) {
                accepted = true;
                watchdog.set_stage("closed_exiting");
                parent.req_close();
            }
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
        phase_driver watchdog(
            parent, "owned_roundtrip", "wait_detach",
            [&] {
                return "phase=" + std::to_string(phase) + " clicked=" + std::to_string(clicked) +
                       " closed=" + std::to_string(closed) +
                       " child_title=" + (child ? std::string(child->title()) : std::string("<null>"));
            },
            [&] {
                if (child && child->mode() == ui::wnd_mode::owned && !clicked)
                    child->req_redraw();
            });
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
                watchdog.set_stage("wait_owned_viewable");
            } else if (phase == 1 && child->title() == "Updated") {
                child->attach(parent, {60, 40, 220, 150});
                require(child->mode() == ui::wnd_mode::embedded, "attach did not restore embedding");
                phase = 2;
                watchdog.set_stage("reattached_closing");
                parent.req_close();
            }
        };
        child = std::make_unique<wnd>(parent, rect{20, 20, 180, 130}, std::move(parent_tasks));
        child->set_title("Elate Owned Roundtrip");
        auto closed_subscription = child->on<ev::closed>([&](const auto &) {
            ++closed;
        });
        auto child_ptr = child->on<ev::ptr>([&](const auto &event) {
            if (child->mode() == ui::wnd_mode::owned && event._phase == ev::ptr_phase::up) {
                watchdog.set_stage("owned_click_handled");
                child->set_title("Updated");
            }
        });
        auto child_frame = child->on<ev::redraw>([&](const auto &) {
            if (child->mode() == ui::wnd_mode::owned && !clicked) {
                if (!driver::viewable(child->title()))
                    return;
                clicked = true;
                watchdog.set_stage("wait_owned_click_effect");
                const auto pos = child->to_physical({12, 12});
                driver::button(child->title(), true, pos._x, pos._y);
                driver::button(child->title(), false, pos._x, pos._y);
            }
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
        phase_driver watchdog(
            parent, "attach_during_owned_event", "wait_owned_viewable",
            [&] {
                return "sent=" + std::to_string(sent) + " attached=" + std::to_string(attached) +
                       " viewable=" + std::to_string(driver::viewable(child.title()));
            },
            [&] {
                if (!sent && child.mode() == ui::wnd_mode::owned)
                    child.req_redraw();
            });
        auto ptr = child.on<ev::ptr>([&](const ev::ptr &event) {
            if (event._phase == ev::ptr_phase::down && !attached) {
                attached = true;
                watchdog.set_stage("reattaching");
                child.attach(parent, {30, 40, 150, 120});
                parent.req_close();
            }
        });
        auto redraw = child.on<ev::redraw>([&](const auto &) {
            if (!sent && child.mode() == ui::wnd_mode::owned) {
                if (!driver::viewable(child.title()))
                    return;
                sent = true;
                watchdog.set_stage("click_sent");
                const auto pos = child.to_physical({20, 20});
                driver::button(child.title(), true, pos._x, pos._y);
                driver::button(child.title(), false, pos._x, pos._y);
            }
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
            phase_driver watchdog(parent, "destroy_hide_leave", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event);
                    pointer && pointer->_phase == ev::ptr_phase::down)
                    child->hide();
                else if (std::holds_alternative<ev::ptr_leave>(event)) {
                    destroyed = true;
                    watchdog.set_stage("child_destroyed");
                    child.reset();
                    parent.req_close();
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent.title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(parent, "destroy_hide_cancel", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
            ui::wnd_hooks child_hooks;
            child_hooks._on_event = [&](const ui::wnd_event &event) {
                if (const auto *pointer = std::get_if<ev::ptr>(&event)) {
                    if (pointer->_phase == ev::ptr_phase::down)
                        child->hide();
                    else if (pointer->_phase == ev::ptr_phase::cancel) {
                        destroyed = true;
                        watchdog.set_stage("child_destroyed");
                        child.reset();
                        parent.req_close();
                    }
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent.title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(parent, "destroy_hide_focus_child", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed) +
                       " parent_refocused=" + std::to_string(parent_refocused);
            });
            auto parent_focus = parent.on<ev::focus>([&](const ev::focus &event) {
                if (destroyed && event._focused) {
                    parent_refocused = true;
                    watchdog.set_stage("parent_refocused");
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
                    watchdog.set_stage("child_destroyed");
                    child.reset();
                }
            };
            child.emplace(parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent.on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent.title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(*parent, "destroy_hide_focus_root", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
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
                    watchdog.set_stage("parent_destroyed");
                    parent.reset();
                }
            };
            child.emplace(*parent, rect{20, 20, 140, 100}, runtime::wnd_tasks{}, std::move(child_hooks));
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent->title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(*parent, "destroy_route_focus_out", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
            auto parent_focus = parent->on<ev::focus>([&](const ev::focus &event) {
                if (injected && !event._focused) {
                    destroyed = true;
                    watchdog.set_stage("parent_destroyed");
                    parent.reset();
                }
            });
            child.emplace(*parent, rect{20, 20, 140, 100});
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent->title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(*parent, "destroy_route_focus_in", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
            child.emplace(*parent, rect{20, 20, 140, 100});
            auto child_focus = child->on<ev::focus>([&](const ev::focus &event) {
                if (event._focused) {
                    destroyed = true;
                    watchdog.set_stage("parent_destroyed");
                    parent.reset();
                }
            });
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent->title()))
                    return;
                injected = true;
                watchdog.set_stage("button_down_sent");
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
            phase_driver watchdog(*parent, "destroy_route_leave", "wait_parent_viewable", [&] {
                return "injected=" + std::to_string(injected) + " destroyed=" + std::to_string(destroyed);
            });
            first_child.emplace(*parent, rect{10, 10, 90, 90});
            second_child.emplace(*parent, rect{110, 10, 190, 90});
            auto first_leave = first_child->on<ev::ptr_leave>([&](const auto &) {
                destroyed = true;
                watchdog.set_stage("parent_destroyed");
                parent.reset();
            });
            auto redraw = parent->on<ev::redraw>([&](const auto &) {
                if (injected || !driver::viewable(parent->title()))
                    return;
                injected = true;
                watchdog.set_stage("clicks_sent");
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
        phase_driver watchdog(parent, "embedded", "wait_batch_1", [&] {
            return "batches=" + std::to_string(batches) + " requests=" + std::to_string(requests) +
                   " child_requests=" + std::to_string(child_requests) + " input=" + input + " closed=" + closed;
        });
        auto frame = parent.on<ev::redraw>([&](const auto &) {
            if (batches != child_requests || batches >= 2)
                return;
            if (!driver::viewable(parent.title()))
                return;
            const bool drag = ++batches == 2;
            watchdog.set_stage(drag ? "batch_2_sent" : "batch_1_sent");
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
        child.show();
        grand.show();
        top.show();
        parent.show();
        require(app.run() == 0 && requests == 2 && child_requests == 1 && closed == "TGCP",
                "parent close did not notify descendants exactly once before their parent");
    }

    void verify_dual_window_close_and_click() {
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
        phase_driver watchdog(
            second, "dual_window_close_and_click", "wait_first_viewable",
            [&] {
                return "requests=" + std::to_string(requests) + " closing=" + std::to_string(closing) +
                       " clicked=" + std::to_string(clicked) + " first_closed=" + std::to_string(first_closed) +
                       " second_closed=" + std::to_string(second_closed) +
                       " first_viewable=" + std::to_string(driver::viewable(first.title())) +
                       " second_title=" + std::string(second.title());
            },
            [&] {
                if (!first_closed && requests == 1)
                    first.req_redraw();
                second.req_redraw();
            });
        auto first_frame = first.on<ev::redraw>([&](const auto &) {
            if (requests == 1) {
                watchdog.set_stage("first_second_close_req");
                first.req_close();
            }
        });
        auto policy = first.on<ev::close_req>([&](const auto &) {
            if (++requests == 1) {
                watchdog.set_stage("first_close_refused");
                first.req_redraw();
            } else {
                watchdog.set_stage("first_closing");
                first.close();
            }
        });
        auto first_done = first.on<ev::closed>([&](const auto &) {
            ++first_closed;
            require(requests == 2 && second.title() == "Elate Second", "wrong close order or window routing");
            watchdog.set_stage("second_click_sent");
            const auto pos = second.to_physical({24, 24});
            driver::button(second.title(), true, pos._x, pos._y);
            driver::button(second.title(), false, pos._x, pos._y);
        });
        auto second_frame = second.on<ev::redraw>([&](const auto &) {
            if (!closing) {
                if (!driver::viewable(first.title()))
                    return;
                closing = true;
                watchdog.set_stage("first_close_sent");
                driver::close(first.title());
            } else if (!clicked && second.title() == "Elate Clicked") {
                clicked = true;
                watchdog.set_stage("second_closing");
                second.req_close();
            }
        });
        auto second_done = second.on<ev::closed>([&](const auto &) {
            ++second_closed;
        });
        first.show();
        second.show();
        require(app.run() == 0 && clicked && first_closed == 1 && second_closed == 1,
                "app did not drive both windows through their final frames and close notifications");
    }

    struct subtest_entry {
            std::string_view _name;
            std::string_view _group;
            void (*_run)();
    };

    constexpr subtest_entry subtests[] = {
        {"task_batch", "lifecycle", verify_task_batch},
        {"shared_queue", "lifecycle", verify_shared_queue},
        {"dynamic_windows", "lifecycle", verify_dynamic_windows},
        {"window_handoff", "lifecycle", verify_window_handoff},
        {"run_recovery", "lifecycle", verify_run_recovery},
        {"dual_window_close_and_click", "lifecycle", verify_dual_window_close_and_click},
        {"embedded_lifetime", "embedded", verify_embedded_lifetime},
        {"embedded_capture_cancel", "embedded", verify_embedded_capture_cancel},
        {"embedded_move_clears_hover", "embedded", verify_embedded_move_clears_hover},
        {"sibling_hover_survives_hide", "embedded", verify_sibling_hover_survives_hide},
        {"embedded", "embedded", verify_embedded},
        {"embedded_react", "embedded", verify_embedded_react},
        {"nested_react_window_host", "react_owned", verify_nested_react_window_host},
        {"react_owned_self_removal", "react_owned", verify_react_owned_self_removal},
        {"react_owned_descendant_reparent", "react_owned", verify_react_owned_descendant_reparent},
        {"react_owned_close_request", "react_owned", verify_react_owned_close_request},
        {"owned_roundtrip", "owned_reparent", verify_owned_roundtrip},
        {"parent_cycles_rejected", "owned_reparent", verify_parent_cycles_rejected},
        {"owned_descendant_tasks", "owned_reparent", verify_owned_descendant_tasks},
        {"attach_during_flush", "owned_reparent", verify_attach_during_flush},
        {"attach_during_owned_event", "owned_reparent", verify_attach_during_owned_event},
        {"detach_rollback", "owned_reparent", verify_detach_rollback},
        {"destroy_during_dispatch", "reentrant_destroy", verify_destroy_during_dispatch},
        {"destroy_during_frame_and_input", "reentrant_destroy", verify_destroy_during_frame_and_input},
    };
}  // namespace

int test_multi_window(std::string_view filter) {
    const bool run_all = filter.empty() || filter == "all";
    int matched = 0;
    for (const auto &entry : subtests) {
        if (!run_all && filter != entry._name && filter != entry._group)
            continue;
        ++matched;
        log_stage(entry._name, "start", entry._group);
        entry._run();
        log_stage(entry._name, "pass", entry._group);
    }
    if (matched == 0) {
        std::cerr << "Unknown multi_window test or group: " << filter << "\nAvailable subtests (group):\n";
        for (const auto &entry : subtests)
            std::cerr << "  " << entry._name << " (" << entry._group << ")\n";
        std::cerr << std::flush;
        return 2;
    }
    return 0;
}
