#include <elt/core/event/queue.hpp>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/input_router.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "suite.hpp"

using namespace elt::core;

namespace {
    struct saved {
            int _doc;
    };

    struct renamed {
            int _doc;
    };

    struct search {
            std::string _query;
    };

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::logic_error(message);
    }

    void scopes_and_types() {
        event_scope workspace, other;
        std::vector<int> status, log;
        auto status_sub = workspace.on<saved>([&](const saved &event) {
            status.push_back(event._doc);
        });
        auto log_sub = workspace.on<saved>([&](const saved &event) {
            log.push_back(event._doc);
        });
        auto unrelated = other.on<saved>([](const auto &) {
            throw std::logic_error("wrong scope");
        });
        auto different = workspace.on<renamed>([](const auto &) {
            throw std::logic_error("wrong event type");
        });
        check(workspace.emit(saved{42}) == 2, "broadcast to both receivers");
        status_sub.reset();
        check(workspace.emit(saved{43}) == 1, "still notifies live receiver");
        check(status == std::vector{42} && log == std::vector{42, 43}, "broadcast payloads");
    }

    void reentrant_lifetime() {
        auto source = std::make_unique<event_scope>();
        const auto target = source->target();
        subscription later, added;
        int calls = 0;
        auto first = source->on<saved>([&](const auto &) {
            later.reset();
            if (++calls == 1) {
                added = target.on<saved>([](const auto &) {
                    throw std::logic_error("unexpected late callback");
                });
            } else {
                source.reset();
            }
        });
        later = source->on<saved>([](const auto &) {
            throw std::logic_error("unsubscribed receiver called");
        });
        check(target.emit(saved{1}) == 1, "new subscription is not in the current dispatch");
        check(target.emit(saved{2}) == 1 && !first && !added && target.expired(), "scope destroyed during dispatch");
        check(target.emit(saved{3}) == 0, "expired scope emitted");
        first.reset();
        added.reset();
    }

    void queue_lifetime() {
        auto queue = std::make_unique<event_queue>();
        auto scope = std::make_unique<event_scope>();
        const auto poster = queue->poster();
        const auto target = scope->target();

        struct status_bar {
                subscription _events;
        };

        std::string last;
        auto log = scope->on<search>([&](const search &event) {
            last = event._query;
        });
        {
            status_bar bar{scope->on<search>([](const auto &) {
                throw std::logic_error("dead bar called");
            })};
            std::jthread worker([&] {
                search event{"original"};
                check(poster.post(target, event), "enqueue");
                event._query = "changed";
            });
            worker.join();
            check(last.empty(), "callback ran on the worker");
        }
        check(queue->dispatch_one() && last == "original", "queue owns event and defers receiver lookup");
        check(poster.post(target, search{"must not deliver"}), "second enqueue");
        scope.reset();
        check(!log && queue->dispatch_one() && last == "original", "destroyed scope dropped queued event");
        event_scope survivor;
        queue.reset();
        check(!poster.post(survivor.target(), saved{4}), "destroyed queue accepted work");
    }

    void control_targets() {
        using elt::ui::ctrl_kind;
        uitree tree;
        const auto root = tree.create(elt::ui::make_ctrl(ctrl_kind::view));
        const auto a = tree.create(elt::ui::make_ctrl(ctrl_kind::button));
        const auto b = tree.create(elt::ui::make_ctrl(ctrl_kind::button));
        check(tree.insert(root, a) && tree.insert(root, b), "attach buttons");
        elt::ui::ctrl_scene scene(tree, root);
        elt::ui::input_router input(scene);
        const auto target_a = tree.control(a)->events();
        const auto target_b = tree.control(b)->events();
        auto wrong = target_b.on<event::ctrl::click>([](const auto &) {
            throw std::logic_error("wrong control");
        });
        auto right = target_a.on<event::ctrl::click>([&](const auto &click) {
            check(click._source == a, "click source");
            tree.remove(a);
        });
        auto later = target_a.on<event::ctrl::click>([](const auto &) {
            throw std::logic_error("dead node called");
        });
        event_queue queue;
        check(queue.post(target_a, event::ctrl::click{a}), "enqueue for control");
        check(input.dispatch_click(a) && !right && !later && target_a.expired(), "control scope lifetime");
        check(queue.dispatch_one() && !input.dispatch_click(a), "dead control dropped queued event");
    }
}  // namespace

int elt::test::run_typed_event() {
    scopes_and_types();
    reentrant_lifetime();
    queue_lifetime();
    control_targets();
    return 0;
}
