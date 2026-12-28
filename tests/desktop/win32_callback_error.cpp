#include <windows.h>

#include <chrono>
#include <elt/app.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <optional>
#include <stdexcept>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        using namespace elt;
        namespace ev = ui::event::wnd;
        namespace input = core::input;

        struct callback_failure {};

        struct sync_failure {};

        struct closed_failure {};

        void require(bool pass, const char *message) {
            if (!pass)
                throw std::runtime_error(message);
        }

        HWND find_window(const char *title) {
            const auto hwnd = FindWindowA("ElateNativeWindow", title);
            require(hwnd != nullptr, "Win32 test window not found");
            return hwnd;
        }

        void verify_callback_exception_recovery() {
            elt::app app;
            wnd first(app);
            wnd second(app);
            first.set_title("Elate Win32 Recovery First");
            second.set_title("Elate Win32 Recovery Second");

            int close_requests = 0;
            int keys = 0;
            auto first_policy = first.on<ev::close_req>([&](const auto &) {
                if (++close_requests == 1)
                    throw callback_failure{};
                first.close();
            });
            auto second_key = second.on<ev::key>([&](const ev::key &event) {
                if (event._input._code == input::key_code::enter && event._input._phase == input::key_phase::down) {
                    ++keys;
                    second.close();
                }
            });

            first.req_close();
            bool caught = false;
            try {
                app.run();
            } catch (const callback_failure &) {
                caught = true;
            }
            require(caught && close_requests == 1, "app.run did not propagate window callback exception");

            first.req_close();
            key(second.title(), input::key_code::enter, true);
            const int exit_code = app.run();
            require(exit_code == 0 && close_requests == 2 && keys == 1,
                    "surviving Win32 windows did not recover after callback exception");
        }

        void verify_sync_callback_exception_recovery() {
            {
                elt::app app;
                wnd first(app);
                wnd second(app);
                auto first_closed = first.on<ev::closed>([](const auto &) {
                    throw sync_failure{};
                });
                bool caught = false;
                try {
                    first.close();
                } catch (const sync_failure &) {
                    caught = true;
                }
                require(caught, "synchronous close() did not propagate callback exception");

                int second_closed = 0;
                auto second_sub = second.on<ev::closed>([&](const auto &) {
                    ++second_closed;
                });
                second.req_close();
                const int exit_code = app.run();
                require(exit_code == 0 && second_closed == 1,
                        "app.run exited early after synchronous close() callback exception");
            }
            {
                elt::app app;
                wnd window(app, ui::wnd_decor::system);
                bool threw = false;
                auto state_sub = window.on<ev::state_changed>([&](const auto &) {
                    if (!threw) {
                        threw = true;
                        throw sync_failure{};
                    }
                });
                window.show();
                bool caught = false;
                try {
                    const bool requested = window.req_maximize();
                    require(!requested, "req_maximize returned without propagating callback exception");
                } catch (const sync_failure &) {
                    caught = true;
                }
                require(caught && threw, "synchronous req_maximize() did not propagate callback exception");

                int closed = 0;
                auto done = window.on<ev::closed>([&](const auto &) {
                    ++closed;
                });
                window.req_close();
                const int exit_code = app.run();
                require(exit_code == 0 && closed == 1,
                        "app.run exited early after synchronous ShowWindow callback exception");
            }
        }

        void verify_external_destroy_closed_exception() {
            {
                elt::app app;
                wnd window(app);
                window.set_title("Elate Win32 External Destroy");
                auto closed = window.on<ev::closed>([](const auto &) {
                    throw closed_failure{};
                });
                auto policy = window.on<ev::close_req>([&](const auto &) {
                    require(DestroyWindow(find_window("Elate Win32 External Destroy")) != FALSE,
                            "external DestroyWindow failed");
                });
                window.req_close();
                bool caught = false;
                try {
                    app.run();
                } catch (const closed_failure &) {
                    caught = true;
                }
                require(caught, "app.run dropped closed subscriber exception during external WM_NCDESTROY");
            }
            {
                elt::app app;
                bool triggered = false;
                runtime::wnd_tasks tasks;
                tasks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
                    if (triggered)
                        return std::nullopt;
                    return std::chrono::milliseconds::zero();
                };
                tasks._run_tasks = [&] {
                    triggered = true;
                    require(DestroyWindow(find_window("Elate Win32 Task Destroy")) != FALSE,
                            "task-triggered external DestroyWindow failed");
                };
                wnd window(app, tasks);
                window.set_title("Elate Win32 Task Destroy");
                auto closed = window.on<ev::closed>([](const auto &) {
                    throw closed_failure{};
                });
                bool caught = false;
                try {
                    app.run();
                } catch (const closed_failure &) {
                    caught = true;
                }
                require(caught && triggered,
                        "app.run dropped closed subscriber exception on sole-window external DestroyWindow");
            }
        }

        void verify_external_post_quit_message() {
            elt::app app;
            bool posted = false;
            runtime::wnd_tasks tasks;
            tasks._next_task = [&]() -> std::optional<std::chrono::milliseconds> {
                if (posted)
                    return std::nullopt;
                return std::chrono::milliseconds::zero();
            };
            tasks._run_tasks = [&] {
                posted = true;
                PostQuitMessage(42);
            };
            wnd window(app, tasks);
            const int exit_code = app.run();
            require(posted && exit_code == 42, "external PostQuitMessage exit code was not preserved");
        }
    }  // namespace

    int run_win32_callback_error() {
        try {
            verify_callback_exception_recovery();
            verify_sync_callback_exception_recovery();
            verify_external_destroy_closed_exception();
            verify_external_post_quit_message();
        } catch (const std::exception &error) {
            std::cerr << "Elate Win32 callback error test: " << error.what() << '\n';
            return 1;
        }
        return 0;
    }
}  // namespace elt::test::desktop
