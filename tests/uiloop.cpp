#include "uiloop.hpp"

#include <elt/core/event/queue.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "suite.hpp"

using namespace std::chrono_literals;
using namespace elt::runtime;

namespace {
    void check(bool ok, const char *why) {
        if (!ok)
            throw std::runtime_error(why);
    }

    struct fake_pump : uiloop_backend {
            std::function<pump_result()> _pump;
            std::function<void(wait_delay)> _wait;
            std::function<void()> _wake;

            pump_result pump(std::size_t budget) override {
                check(budget == 64, "native event budget");
                return _pump();
            }

            void wait(wait_delay delay) override {
                _wait(delay);
            }

            void wake() override {
                if (_wake)
                    _wake();
            }
    };

    void fair_batch() {
        std::vector<std::string> calls;
        fake_pump p;
        p._pump = [&]() -> pump_result {
            calls.emplace_back("native");
            if (calls.size() == 1)
                return {true, {}};
            return {false, 7};
        };
        p._wait = [](auto) {
            throw std::runtime_error("blocked before draining busy native work");
        };
        auto result = run_uiloop(p, {{},
                                     [] {
                                         return wait_delay{0ms};
                                     },
                                     [&] {
                                         calls.emplace_back("task");
                                     },
                                     [&] {
                                         calls.emplace_back("frame");
                                     }});
        check(result == 7, "exit code");
        check(calls == std::vector<std::string>{"native", "task", "frame", "native"}, "ordering/fairness");
    }

    void idle_timer() {
        bool alive = true, got_timer = false;
        unsigned waits = 0, frames = 0;
        fake_pump p;
        p._pump = [] {
            return pump_result{};
        };
        p._wait = [&](wait_delay delay) {
            if (waits++ == 0) {
                check(delay == 25ms, "did not wait for the timer deadline");
                got_timer = true;
            } else {
                check(!delay, "an empty task queue should block without a timeout");
                alive = false;
            }
        };
        check(run_uiloop(p, {[&] {
                                 return alive;
                             },
                             [&]() -> wait_delay {
                                 return !waits ? wait_delay{25ms} : got_timer ? wait_delay{0ms} : std::nullopt;
                             },
                             [&] {
                                 check(got_timer, "timer dispatch");
                                 got_timer = false;
                             },
                             [&] {
                                 ++frames;
                             }}) == 0,
              "normal exit");
        check(waits == 2 && frames == 2, "idle loop did not sleep");
    }

    void queued_frame_does_not_block() {
        fake_pump p;
        int frames = 0;
        p._pump = [] {
            return pump_result{};
        };
        p._wait = [](auto) {
            throw std::logic_error("blocked with another frame queued");
        };
        check(run_uiloop(p, {[&] {
                                 return frames < 2;
                             },
                             {},
                             {},
                             [&] {
                                 ++frames;
                             },
                             [&] {
                                 return frames == 1;
                             }}) == 0 &&
                  frames == 2,
              "frame queued during flush was lost");
    }

    void posted_event_wakes_idle_loop() {
        struct completion {
                int _id;
        };

        elt::core::event_queue queue;
        elt::core::event_scope scope;
        bool alive = true;
        int wakes = 0, waits = 0;
        const auto ui_thread = std::this_thread::get_id();
        auto receiver = scope.on<completion>([&](const completion &event) {
            check(std::this_thread::get_id() == ui_thread && event._id == 7, "dispatch is not on UI thread");
            alive = false;
        });
        fake_pump p;
        p._pump = [] {
            return pump_result{};
        };
        p._wake = [&] {
            ++wakes;
        };
        p._wait = [&](wait_delay delay) {
            ++waits;
            check(!delay, "expected an idle blocking wait");
            std::jthread worker([poster = queue.poster(), target = scope.target()] {
                check(poster.post(target, completion{7}), "worker post failed");
            });
            worker.join();
            check(wakes == 1, "posting did not wake the platform pump");
        };
        check(run_uiloop(p, {[&] {
                                 return alive;
                             },
                             {},
                             {},
                             {},
                             {},
                             &queue}) == 0 &&
                  waits == 1 && queue.pending() == 0,
              "queued event dispatch failed");
        check(queue.post(scope.target(), completion{8}) && wakes == 1,
              "queue still references the old pump after loop exit");
    }

    void nested_loop_rejected() {
        fake_pump p, nested;
        p._pump = [&]() -> pump_result {
            bool rejected{};
            try {
                run_uiloop(nested, {});
            } catch (const std::logic_error &) {
                rejected = true;
            }
            check(rejected, "a callback could start a second UI loop on the same thread");
            return {false, 5};
        };
        check(run_uiloop(p, {}) == 5, "nested loop affected outer exit");
        nested._pump = [] {
            return pump_result{false, 8};
        };
        check(run_uiloop(nested, {}) == 8, "UI thread could not run another loop after exit");
    }

    void close_before_render() {
        bool alive = true;
        fake_pump p;
        p._pump = [&] {
            alive = false;
            return pump_result{};
        };
        p._wait = [](auto) {
            throw std::runtime_error("wait after close");
        };
        check(run_uiloop(p, {[&] {
                                 return alive;
                             },
                             []() -> wait_delay {
                                 throw std::runtime_error("ran task phase after close");
                             },
                             [] {},
                             [] {
                                 throw std::runtime_error("painted after close");
                             }}) == 0,
              "close");
    }
}  // namespace

int elt::test::run_uiloop() {
    try {
        fair_batch();
        idle_timer();
        queued_frame_does_not_block();
        posted_event_wakes_idle_loop();
        close_before_render();
        nested_loop_rejected();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
