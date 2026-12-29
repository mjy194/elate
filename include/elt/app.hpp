#pragma once

#include <elt/core/event/queue.hpp>
#include <elt/runtime/wnd_tasks.hpp>
#include <elt/wnd.hpp>
#include <memory>

namespace elt::runtime {
    int run_desktop(ui::wnd &, const wnd_tasks &);
}  // namespace elt::runtime

namespace elt {
    // One UI thread, one event queue and one loop. Windows register on construction;
    // the caller owns them and may create additional windows from UI callbacks.
    class app final {
        public:
            app();
            explicit app(core::event_queue &events);  // Borrowed; must outlive the app.
            ~app();
            app(const app &) = delete;
            app &operator=(const app &) = delete;

            core::event_queue &events() noexcept;
            int run();  // Returns when no top-level window remains. Never nest UI loops.

        private:
            friend class ui::wnd;
            friend int run(ui::wnd &);
            friend int runtime::run_desktop(ui::wnd &, const runtime::wnd_tasks &);
            void attach(ui::wnd &, const runtime::wnd_tasks &);
            void promote(ui::wnd &);
            void demote(ui::wnd &);
            struct impl;
            std::shared_ptr<impl> _impl;
    };
}  // namespace elt
