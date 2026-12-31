#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "wnd_backend.hpp"

namespace elt::test {

    class mock_recording_painter final : public gfx::painter {
        public:
            struct fill_op {
                    elt::rect _area;
                    gfx::color _color;
            };

            struct stroke_op {
                    elt::rect _area;
                    gfx::color _color;
                    int _width;
            };

            struct text_op {
                    elt::rect _area;
                    std::string _text;
                    gfx::color _color;
            };

            void fill(elt::rect area, gfx::color color) override {
                _fills.push_back({area, color});
            }

            void stroke_rect(elt::rect area, gfx::color color, int width) override {
                _strokes.push_back({area, color, width});
            }

            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect area, std::string_view text, gfx::color color, gfx::text_align,
                           gfx::font_desc) override {
                _texts.push_back({area, std::string(text), color});
            }

            void push_clip(elt::rect area) override {
                _clips.push_back(_clips.empty() ? area : _clips.back().intersect(area));
            }

            void pop_clip() noexcept override {
                if (!_clips.empty())
                    _clips.pop_back();
            }

            void clear() {
                _fills.clear();
                _strokes.clear();
                _texts.clear();
                _clips.clear();
            }

            std::vector<fill_op> _fills;
            std::vector<stroke_op> _strokes;
            std::vector<text_op> _texts;
            std::vector<elt::rect> _clips;
    };

    class mock_wnd_backend final : public runtime::wnd_backend {
        public:
            mock_wnd_backend(ui::wnd_decor decor, elt::szf client_sz, runtime::wnd_backend_hooks hooks, float scale);
            ~mock_wnd_backend() override;

            void show() override;
            void req_close() override;
            void close() override;
            void release() override;
            void set_owner(wnd_backend *owner) override;
            void title(std::string_view text) override;
            elt::szf client_sz() const override;
            float scale() const override;
            ui::wnd_state state() const override;
            ui::wnd_caps caps() const override;
            bool minimize() override;
            bool maximize() override;
            bool restore() override;
            bool can_pick_screen_color() const override;
            bool pick_screen_color(std::uint64_t request) override;
            void cancel_screen_pick() override;
            std::optional<elt::rect> surface() const override;
            void present() override;
            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) const override;

            // Test control helpers.
            void dispatch_event(const ui::wnd_event &event);
            void queue_event(ui::wnd_event event);
            bool pump_one();
            bool has_queued_events() const noexcept;
            ui::wnd_hit query_hit(elt::ptf pos) const;
            void set_scale(float scale, bool notify = true);
            void set_client_sz(elt::szf size, bool notify = true);
            void set_caps(ui::wnd_caps caps, bool notify = false);
            void set_state(ui::wnd_state state, bool notify = false);
            void trigger_damage();

            ui::wnd_decor _decor{};
            elt::szf _size{};
            float _scale{1.0f};
            ui::wnd_state _state{ui::wnd_state::normal};
            ui::wnd_caps _caps{._minimize = true, ._maximize = true, ._move = true, ._resize = true};
            std::string _title;
            wnd_backend *_owner{};
            bool _shown{};
            bool _closed{};
            bool _released{};
            int _present_count{};
            int _req_close_count{};
            int _minimize_count{};
            int _maximize_count{};
            int _restore_count{};
            bool _picking{};
            std::uint64_t _pick_request{};
            mock_recording_painter _painter;

        private:
            runtime::wnd_backend_hooks _hooks;
            std::deque<ui::wnd_event> _events;
    };

    // RAII test harness for configuring and inspecting mock_wnd_backend instances.
    class mock_backend_scope final {
        public:
            mock_backend_scope();
            ~mock_backend_scope();
            mock_backend_scope(const mock_backend_scope &) = delete;
            mock_backend_scope &operator=(const mock_backend_scope &) = delete;

            void set_default_scale(float scale);
            void fail_next_create(bool fail);
            void set_on_wait(std::function<void()> callback);
            const std::vector<mock_wnd_backend *> &live_windows() const;
            mock_wnd_backend *last_window() const;
            int total_created() const;
    };

}  // namespace elt::test
