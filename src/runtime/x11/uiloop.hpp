#pragma once

#include <poll.h>

#include <elt/core/event/scope.hpp>
#include <list>
#include <vector>

#include "../uiloop.hpp"
#include "native_wnd.hpp"

namespace elt::runtime::x11 {
    class uiloop final : public uiloop_backend {
        public:
            struct source {
                    core::event_target _lifetime;
                    native_wnd &_window;
                    native_wnd::handler _dispatch;

                    bool active() const {
                        return !_lifetime.expired() && _window.alive();
                    }
            };

            uiloop();
            ~uiloop() override;
            uiloop(const uiloop &) = delete;
            uiloop &operator=(const uiloop &) = delete;

            void attach(source);
            pump_result pump(std::size_t budget) override;
            void wait(wait_delay) override;
            void wake() override;

        private:
            std::list<source> _sources;
            std::vector<pollfd> _fds;
            int _wakeup;
    };
}  // namespace elt::runtime::x11
