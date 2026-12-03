#pragma once

#include <X11/Xlib.h>

#include "../uiloop.hpp"

namespace elt::runtime::x11 {
    class uiloop final : public uiloop_backend {
        public:
            // Returning false stops the current native batch immediately.
            using handler = std::function<bool(const XEvent &)>;
            uiloop(Display *, handler);
            ~uiloop() override;
            uiloop(const uiloop &) = delete;
            uiloop &operator=(const uiloop &) = delete;

            pump_result pump(std::size_t budget) override;
            void wait(wait_delay) override;
            void wake() override;

        private:
            Display *_display;
            handler _dispatch;
            int _wakeup;
    };
}  // namespace elt::runtime::x11
