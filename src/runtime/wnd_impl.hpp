#pragma once

#include <elt/app.hpp>
#include <elt/gfx/display_list.hpp>
#include <vector>

#include "wnd_backend.hpp"

namespace elt::ui {
    struct wnd::impl {
            wnd_hooks _hooks;
            std::string _title{"Elate"};
            core::event_scope _subscriptions;
            std::unique_ptr<core::event_scope> _presentation{std::make_unique<core::event_scope>()};
            runtime::wnd_tasks _tasks;
            std::function<void(const wnd_event &)> _route_event;
            std::weak_ptr<app::impl> _app;
            app *_app_owner{};
            bool _closed{};
            bool _record_pending{true};
            bool _present_pending{};
            bool _recording{};
            bool _close_after_record{};
            bool _asking_close{};
            bool _close_after_request{};
            float _ui_scale{1.0f};
            gfx::display_list _frame;
            std::optional<elt::rect> _frame_area;

            struct ref {
                    impl *_ptr{};
                    core::event_target _lifetime;

                    impl *get() const noexcept {
                        return !_lifetime.expired() && !_ptr->_closed ? _ptr : nullptr;
                    }
            };

            ref reference() noexcept {
                return {this, _subscriptions.target()};
            }

            impl *_parent{};
            ref _owned_owner;
            std::vector<ref> _children;
            elt::rect _bounds{};
            float _device_scale{1};
            bool _shown{}, _closing{}, _waiting_for_commit{}, _owned{};
            std::uint64_t _attachment_generation{};
            unsigned _close_requests{};

            // Input ownership lives at the native root, not at every nesting level.
            ref _focus, _hover, _capture;
            unsigned _buttons{};
            unsigned _swallow_buttons{};
            elt::ptf _last_pos{};
            // Destroy the backend first: native teardown may still reach its private adapter.
            std::unique_ptr<runtime::wnd_backend> _backend;

            impl(wnd_decor, wnd_hooks, elt::szf);
            impl(impl &, elt::rect, runtime::wnd_tasks, wnd_hooks);
            ~impl();
            void dispatch(const wnd_event &);
            void retire_backend();
            void replay(gfx::painter &, elt::rect) const;
            void request_close_now();
            bool can_record(const runtime::wnd_tasks &) const;
            bool has_frame_work(const runtime::wnd_tasks &) const;
            void flush_frame(const runtime::wnd_tasks &);
            void record(const runtime::wnd_tasks &, elt::rect);
            void compose(gfx::painter &, elt::rect);
            void invalidate();
            void close_children(bool notify);
            void clear_hover(bool notify);
            void release_input(bool notify);
            void update_metrics();
            bool route_input(const wnd_event &);
            impl &root() noexcept;
            float scale() const;
            elt::rect pixels() const;
            elt::ptf local(elt::ptf) const;
            impl *hit(elt::pt);
            void create_backend(wnd_decor, elt::szf, runtime::wnd_backend *owner = nullptr);
    };
}  // namespace elt::ui
