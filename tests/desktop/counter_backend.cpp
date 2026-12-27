#include <algorithm>
#include <cmath>
#include <elt/core/event/queue.hpp>
#include <elt/runtime/desktop.hpp>
#include <elt/runtime/react_panel.hpp>
#include <elt/ui/frame.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "counter_scene.hpp"
#include "counter_test.hpp"
#include "driver.hpp"

namespace {
    namespace wnd_ev = elt::ui::event::wnd;
    using namespace elt;
    using namespace elt::ui;
    using namespace elt::example::counter;
    namespace driver = elt::test::desktop;
    namespace input = elt::core::input;

    void require(bool pass, const char *message) {
        if (!pass)
            throw std::runtime_error(message);
    }

    void verify_worker_event() {
        using namespace std::chrono_literals;

        struct saved {
                int _doc;
        };

        core::event_scope workspace;
        core::event_queue queue;
        wnd window(wnd_decor::none, {}, {120, 80});
        window.set_title("Elate worker event test");
        const auto ui_thread = std::this_thread::get_id();
        int status_count = 0, log_count = 0;
        auto status = workspace.on<saved>([&](const saved &event) {
            require(event._doc == 7 && std::this_thread::get_id() == ui_thread, "worker event not on UI thread");
            ++status_count;
        });
        auto log = workspace.on<saved>([&](const saved &) {
            ++log_count;
            window.close();
        });
        std::jthread worker;
        window.show();
        const auto result = runtime::run_desktop(
            window, {{},
                     {},
                     [&](gfx::painter &painter, elt::rect area) {
                         painter.fill(area, surface);
                         if (worker.joinable())
                             return;
                         worker = std::jthread([poster = queue.poster(), target = workspace.target()] {
                             std::this_thread::sleep_for(40ms);
                             poster.post(target, saved{7});
                         });
                     },
                     &queue});
        require(result == 0 && status_count == 1 && log_count == 1, "worker event did not wake native desktop");
    }

    // Record through the normal desktop display list; assert actual composited framebuffer pixels.
    void paint_outline_probe(gfx::painter &painter) {
        constexpr gfx::outline_point triangle[]{{0, 0, true}, {960, 0},   {0, 960},  {120, 120, true},
                                                {120, 300},   {300, 300}, {300, 120}};
        painter.fill({40, 12, 64, 36}, {0, 0, 0});
        painter.fill({40, 15, 64, 20}, {16, 80, 144});
        const gfx::clip_guard clipped(painter, {40, 12, 60, 36});
        gfx::scaled_painter scaled(painter, 1.5f, {40, 12});
        gfx::draw_outline(scaled, {0, 0, 16, 16}, triangle, {255, 255, 255}, {0, 0, 0, 0});
    }

    void verify_outline_probe(std::string_view title) {
        require(driver::pixel(title, 41, 13, {255, 255, 255}), "outline opaque interior missing");
        require(driver::pixel(title, 44, 16, {16, 80, 144}), "counter-wound hole lost its original backdrop");
        require(driver::pixel(title, 50, 25, {128, 128, 128}), "diagonal coverage not rasterized at device DPI");
        require(driver::pixel(title, 60, 13, {0, 0, 0}), "outline escaped destination clip");
        require(driver::pixel(title, 57, 29, {0, 0, 0}), "outline painted outside its edges");
    }

    void paint_round_probe(gfx::painter &painter) {
        painter.fill({64, 12, 102, 34}, {0, 0, 0});
        painter.fill({64, 14, 66, 15}, {16, 80, 144});
        const gfx::clip_guard clipped(painter, {64, 12, 96, 34});
        gfx::scaled_painter scaled(painter, 1.5f, {64, 12});
        scaled.fill_round_rect({0, 0, 24, 12}, {255, 255, 255}, 6);
    }

    void verify_round_probe(std::string_view title) {
        require(driver::pixel(title, 64, 12, {0, 0, 0}), "round corner erased an uncovered pixel");
        require(driver::pixel(title, 64, 14, {16, 80, 144}), "rounded fill overwrote a nonuniform backdrop");
        require(driver::pixel(title, 66, 14, {66, 66, 66}), "round edge did not blend at the scaled radius");
        require(driver::pixel(title, 82, 12, {255, 255, 255}), "rounded fill lost its opaque core");
        require(driver::pixel(title, 96, 21, {0, 0, 0}), "rounded fill escaped its clip");
    }

    void paint_alpha_probe(gfx::painter &p) {
        p.fill({7, 42, 85, 70}, {16, 48, 136});
        p.fill({8, 44, 18, 54}, {208, 32, 16, 0});
        p.fill({18, 44, 28, 54}, {208, 32, 16, 128});
        p.fill({28, 44, 38, 54}, {208, 32, 16});
        const gfx::clip_guard clip(p, {40, 42, 77, 68});
        p.fill_round_rect({40, 42, 82, 68}, {208, 32, 16, 128}, 6);
        p.stroke_round_rect({42, 44, 76, 66}, {32, 240, 0, 128}, 5, 2);
        p.draw_line({46, 58}, {66, 58}, {32, 240, 0, 128});
    }

    void verify_alpha_probe(std::string_view title) {
        require(driver::pixel(title, 12, 46, {16, 48, 136}), "zero alpha changed destination");
        require(driver::pixel(title, 22, 46, {112, 40, 76}), "half alpha fill is not source over");
        require(driver::pixel(title, 32, 46, {208, 32, 16}), "opaque endpoint changed");
        require(driver::pixel(title, 40, 42, {16, 48, 136}), "an outside rounded corner was painted");
        require(driver::pixel(title, 55, 44, {72, 140, 38}), "nested translucent round border did not blend once");
        require(driver::pixel(title, 55, 55, {112, 40, 76}), "rounded border leaked into interior");
        require(driver::pixel(title, 55, 58, {72, 140, 38}), "native line ignored alpha");
        require(driver::pixel(title, 78, 55, {16, 48, 136}), "alpha compositing escaped clip");
    }

    void verify_commit_frame() {
        constexpr std::string_view title = "Elate commit frame test";
        constexpr gfx::color before{40, 65, 100}, after{140, 75, 45};
        wnd window(wnd_decor::none, {}, {120, 80});
        window.set_title(title);
        runtime::react_host host;
        const auto &tree = host.uitree();
        host.evaluate(R"(
        var bridge = globalThis.__elateReactHost;
        var old = bridge.create('text');
        bridge.text(old, 'before');
        bridge.move(bridge.root, old);
    )");
        int recordings{}, task_stage{};
        window.show();
        const auto result = runtime::run_desktop(
            window,
            {[&] {
                 return host.next_task_delay();
             },
             [&] {
                 host.drain_ready_tasks();
                 if (task_stage == 0) {
                     require(recordings == 1, "first frame was not settled");
                     verify_outline_probe(title);
                     verify_round_probe(title);
                     verify_alpha_probe(title);
                     host.evaluate(R"(
                    if (!tick) throw Error('timer did not wake the loop');
                    bridge.beginCommit();
                    bridge.remove(bridge.root, old);
                    setTimeout(() => { tick = 2; }, 30);
                )");
                     require(host.committing() && tree.size() == 1, "missing intermediate tree");
                     window.req_redraw();
                     driver::damage(title);
#if defined(_WIN32)
                     require(driver::pixel(title, 10, 10, before), "nested paint exposed an incomplete commit");
#endif
                 } else if (task_stage == 1) {
                     require(recordings == 1, "an incomplete commit recorded a frame");
                     host.evaluate(R"(
                    if (tick !== 2) throw Error('continuation timer did not wake');
                    const replacement = bridge.create('text');
                    bridge.text(replacement, 'after');
                    bridge.move(bridge.root, replacement);
                    bridge.endCommit();
                )");
                 } else {
                     require(recordings == 2 && driver::pixel(title, 10, 10, after),
                             "completed commit did not present exactly one new frame");
                     window.close();
                 }
                 ++task_stage;
             },
             [&](gfx::painter &painter, elt::rect area) {
                 const auto root = tree.inspect(host.root());
                 require(root && root->_children.size() == 1, "frame traversed a partial tree");
                 const auto label = tree.inspect(root->_children.front())->_text;
                 ++recordings;
                 painter.fill(area, label == "before" ? before : after);
                 paint_outline_probe(painter);
                 paint_round_probe(painter);
                 paint_alpha_probe(painter);
                 if (recordings == 1)
                     host.evaluate("var tick = 0; setTimeout(() => Promise.resolve().then(() => { tick = 1; }), 30)");
                 else
                     host.evaluate("setTimeout(() => {}, 30)");
             },
             nullptr,
             [&] {
                 return host.committing();
             }});
        require(result == 0 && task_stage == 3, "commit frame probe did not finish");
    }

    struct counter_app {
            runtime::react_host _ui;
            std::optional<wnd_action> _frame_armed;
            std::string _title;
            wnd_decor _decor{wnd_decor::custom};
            wnd *_wnd{};
            bool _test{}, _tab_seen{};
            int _stage{}, _close_requests{}, _closed{};
            int _recorded{}, _before_expose{};
            observed_ctrl _first_button{}, _first_label{};
            elt::szf _original{};

            bool custom() const {
                return _decor == wnd_decor::custom;
            }

            int pixels(float units) const {
                return static_cast<int>(std::lround(units * _wnd->scale()));
            }

            elt::rect bounds() const {
                const auto size = _wnd->client_sz();
                return {0, 0, pixels(size._w), pixels(size._h)};
            }

            frame make_frame() const {
                const auto area = bounds();
                return {area.width(), area.height(), pixels(32), _wnd->caps(), _wnd->state() == wnd_state::maximized};
            }

            int content_top() const {
                return custom() ? make_frame().content_top() : 0;
            }

            void layout(elt::rect area) {
                const int top_px = content_top();
                const float scale = _wnd->scale();
                const int logical_w = static_cast<int>(std::floor(static_cast<double>(area.width()) / scale));
                const int logical_h =
                    static_cast<int>(std::floor(static_cast<double>(std::max(0, area.height() - top_px)) / scale));
                _ui.controls().layout({0, 0, logical_w, logical_h});
                _ui.input().reconcile();
            }

            void paint(gfx::painter &painter, elt::rect area) {
                if (_test)
                    ++_recorded;
                layout(area);
                const int top_px = content_top();
                painter.fill(area, surface);
                {
                    const gfx::clip_guard clip(painter, {area._left, area._top + top_px, area._right, area._bottom});
                    gfx::scaled_painter scaled(painter, _wnd->scale(), {area._left, area._top + top_px});
                    _ui.controls().paint(scaled, _ui.input().visuals());
                }
                if (custom())
                    make_frame().paint(painter, _title, _frame_armed);
            }

            void pointer(const wnd_ev::ptr &event) {
                if (event._btn != wnd_ev::btn::none && event._btn != wnd_ev::btn::left)
                    return;
                const int x = pixels(event._pos._x), y = pixels(event._pos._y);
                if (event._phase == wnd_ev::ptr_phase::cancel) {
                    const bool had_frame_action = _frame_armed.has_value();
                    _frame_armed.reset();
                    if (_ui.input().dispatch(_ui.input().pointer(ptr_phase::cancel)) || had_frame_action)
                        _wnd->req_redraw();
                    return;
                }
                if (event._phase == wnd_ev::ptr_phase::down && custom()) {
                    _frame_armed = make_frame().action_at(x, y);
                    if (_frame_armed) {
                        _wnd->req_redraw();
                        return;
                    }
                }
                if (_frame_armed) {
                    if (event._phase != wnd_ev::ptr_phase::up)
                        return;
                    const auto action = *_frame_armed;
                    _frame_armed.reset();
                    if (make_frame().action_at(x, y) == action) {
                        switch (action) {
                            case wnd_action::close:
                                _wnd->req_close();
                                break;
                            case wnd_action::minimize:
                                static_cast<void>(_wnd->req_minimize());
                                break;
                            case wnd_action::maximize_restore:
                                if (_wnd->state() == wnd_state::maximized)
                                    static_cast<void>(_wnd->req_restore());
                                else
                                    static_cast<void>(_wnd->req_maximize());
                                break;
                        }
                    }
                    _wnd->req_redraw();
                    return;
                }
                layout(bounds());
                const auto phase = event._phase == wnd_ev::ptr_phase::down ? ptr_phase::down
                                   : event._phase == wnd_ev::ptr_phase::up ? ptr_phase::up
                                                                           : ptr_phase::move;
                const int top_px = content_top();
                const float scale = _wnd->scale();
                const elt::pt logical_pos{gfx::unscale_coord(x, scale), gfx::unscale_coord(y, scale, top_px)};
                const auto result = _ui.input().pointer(phase, logical_pos);
                runtime::react_scene_adapter(_ui).dispatch(result);
                if (result._handled)
                    _wnd->req_redraw();
                if (_test && event._phase == wnd_ev::ptr_phase::up)
                    observe_release();
            }

            void observe_release() {
                layout(bounds());
                const auto rows = observe(_ui);
                if (_stage == 1) {
                    require(rows.size() == 2 && rows[0]._text == "0", "outside release changed count");
                    _stage = 2;
                } else if (_stage == 2) {
                    require(rows.size() == 2 && rows[0]._id == _first_button._id && rows[1]._id == _first_label._id &&
                                rows[1]._text == "1",
                            "click failed to repurpose the same nodes");
                    _stage = 3;
                    _ui.evaluate("setTimeout(() => { globalThis.elateTimerRan = true; }, 30)");
                }
            }

            void keyboard(const input::key_event &event) {
                layout(bounds());
                const auto result = _ui.input().key(event);
                runtime::react_scene_adapter(_ui).dispatch(result);
                if (result._handled)
                    _wnd->req_redraw();
                if (!_test)
                    return;

                if (_stage == 1 && event._code == input::key_code::tab && event._phase == input::key_phase::down) {
                    require(_ui.input().focused() == _first_button._id, "Tab did not focus the native button");
                    _tab_seen = true;
                }
                if (_stage == 9 && event._code == input::key_code::enter && event._phase == input::key_phase::up) {
                    layout(bounds());
                    const auto rows = observe(_ui);
                    require(rows.size() == 2 && rows[0]._id == _first_label._id && rows[0]._text == "2" &&
                                rows[1]._id == _first_button._id && _ui.input().focused() == _first_button._id,
                            "Enter did not trigger the same React handler exactly once");
                    _stage = 4;
                    const auto area = bounds();
                    driver::resize(_title, area.width() + 48, area.height() + 30);
                }
            }

            void on_event(const wnd_event &event) {
                if (const auto *ptr = std::get_if<wnd_ev::ptr>(&event)) {
                    pointer(*ptr);
                    return;
                }
                if (const auto *key = std::get_if<wnd_ev::key>(&event)) {
                    keyboard(key->_input);
                    return;
                }
                if (const auto *focus = std::get_if<wnd_ev::focus>(&event)) {
                    if (_ui.input().focus(focus->_focused))
                        _wnd->req_redraw();
                    return;
                }
                if (std::holds_alternative<wnd_ev::close_req>(event)) {
                    ++_close_requests;
                    if (!_test || _close_requests > 1)
                        _wnd->close();
                    else {
                        require(_stage == 5, "first close arrived too early");
                        _stage = 6;
                        _wnd->req_redraw();  // Refusal must leave the window alive and drawable.
                    }
                } else if (std::holds_alternative<wnd_ev::closed>(event)) {
                    ++_closed;
                    _wnd->close();  // Idempotent even from the final notification.
                    _wnd->req_close();
                } else if (_test && std::holds_alternative<wnd_ev::metrics_changed>(event) && _stage == 4) {
                    require(_wnd->client_sz() != _original && _wnd->scale() > 0, "stale metrics notification");
                    _stage = 5;
                    _wnd->req_close();
                }
            }

            void after_paint() {
                if (!_test)
                    return;
                const auto &title = _title;
                if (_stage == 0) {
                    driver::verify_decor(title, _decor);
                    const auto rows = observe(_ui);
                    require(rows.size() == 2 && rows[0]._text == "0" && rows[1]._type == "button",
                            "initial Counter layout");
                    _first_label = rows[0];
                    _first_button = rows[1];
                    const auto r = _first_button._rect;
                    const int top_px = content_top();
                    const auto x = pixels(static_cast<float>(r._left + 4));
                    const auto y = top_px + pixels(static_cast<float>(r._top + 4));
                    _original = _wnd->client_sz();
                    _stage = 1;
                    driver::key(title, input::key_code::tab, true);
                    driver::key(title, input::key_code::tab, false);
                    driver::button(title, true, x, y);
                    driver::button(title, false, 0, 0);
                    driver::button(title, true, x, y);
                    driver::button(title, false, x, y);
                } else if (_stage == 6) {
                    _stage = 7;
                    driver::close(title);  // Same close path as the window manager.
                }
            }

            void verify_pixels() {
                const auto rows = observe(_ui);
                require(rows.size() == 2 && rows[0]._id == _first_button._id, "wrong repaint snapshot");
                const auto now = rows[0]._rect;
                const auto before = _first_button._rect;
                const int top_px = content_top();
                require(driver::pixel(_title, pixels(static_cast<float>(now._left + 4)),
                                      top_px + pixels(static_cast<float>(now._top + 4)), btn::normal_fill) &&
                            driver::pixel(_title, pixels(static_cast<float>(before._left + 4)),
                                          top_px + pixels(static_cast<float>(before._top + 4)), surface),
                        "button was not repainted at its new location");
            }

            int run(bool test, std::string_view mode, std::string_view bundle) {
                _test = test;
                if (mode == "--system")
                    _ui.evaluate("globalThis.elateDemoDecorations='system'");
                if (mode == "--none")
                    _ui.evaluate("globalThis.elateDemoDecorations='none'");
                _ui.evaluate(bundle);
                _decor = _ui.take_window_decor();
                _title = _ui.window_title();
                const auto expected = mode == "--system" ? wnd_decor::system
                                      : mode == "--none" ? wnd_decor::none
                                                         : wnd_decor::custom;
                require(_decor == expected, "React did not apply the requested decorations");
                wnd window(_decor,
                           {[this](const wnd_event &event) {
                                on_event(event);
                            },
                            [this](elt::ptf pos) {
                                return _wnd && custom() ? make_frame().hit(pixels(pos._x), pixels(pos._y))
                                                        : wnd_hit::client;
                            }},
                           {340, 235});
                _wnd = &window;
                if (_test) {
                    _title += _decor == wnd_decor::system ? " [system test]"
                              : _decor == wnd_decor::none ? " [none test]"
                                                          : " [custom test]";
                }
                window.set_title(_title);
                window.show();
                const auto result = runtime::run_desktop(
                    window,
                    {[this] {
                         return _ui.next_task_delay();
                     },
                     [this] {
                         _ui.drain_ready_tasks();
                         if (_test && _stage == 3) {
                             _ui.evaluate("if (!globalThis.elateTimerRan) throw new Error('idle timer did not run')");
                             _before_expose = _recorded;
                             verify_pixels();
                             driver::damage(_title);
                             _ui.evaluate("setTimeout(() => { globalThis.elateExposed = true; }, 30)");
                             _stage = 8;
                             return;
                         }
                         if (_test && _stage == 8) {
                             _ui.evaluate(
                                 "if (!globalThis.elateExposed) throw new Error('exposure probe timer did not run')");
                             verify_pixels();
                             require(_recorded == _before_expose, "native exposure unexpectedly recorded a frame");
                             _stage = 9;
                             driver::key(_title, input::key_code::enter, true);
                             driver::key(_title, input::key_code::enter, true, true);
                             driver::key(_title, input::key_code::enter, false);
                             return;
                         }
                         _wnd->req_redraw();
                     },
                     [this](gfx::painter &painter, elt::rect area) {
                         paint(painter, area);
                         after_paint();
                     }});
                if (_test) {
                    require(result == 0 && _stage == 7 && _tab_seen && _close_requests == 2 && _closed == 1,
                            "wrong close sequence");
                    wnd default_close(wnd_decor::none, {}, {120, 80});
                    require(default_close.title() == "Elate", "plain window lost its default title");
                    default_close.req_close();
                    require(runtime::run_desktop(default_close) == 0, "default close did not end the loop");
                    require(
                        !default_close.req_minimize() && !default_close.req_maximize() && !default_close.req_restore(),
                        "closed window accepted another action");
                    int paint_closed = 0;
                    wnd paint_close(wnd_decor::none,
                                    {[&](const wnd_event &event) {
                                         if (std::holds_alternative<wnd_ev::closed>(event))
                                             ++paint_closed;
                                     },
                                     {}},
                                    {120, 80});
                    paint_close.set_title("Elate paint close test");
                    paint_close.show();
                    const int paint_result = runtime::run_desktop(
                        paint_close, {{}, {}, [&](gfx::painter &painter, elt::rect area) {
                                          paint_close.close();
                                          painter.fill(
                                              area, surface);  // The recorder stays valid until this callback returns.
                                      }});
                    require(paint_result == 0 && paint_closed == 1, "close from paint did not finish safely");
                    verify_worker_event();
                    verify_commit_frame();
                    std::cout << "Counter: mouse, Tab/Enter, cached exposure, resize, close, worker wake and commit "
                                 "frame passed\n";
                }
                return result;
            }
    };

}  // namespace

int test_counter_backend(std::string_view bundle, std::string_view mode) {
    return counter_app{}.run(true, mode, bundle);
}
