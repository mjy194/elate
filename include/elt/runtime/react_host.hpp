#pragma once

#include <chrono>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/wnd.hpp>
#include <functional>
#include <memory>
#include <string_view>

namespace elt::runtime {

    // Single UI thread. Caller owns the host event loop.
    class react_host {
        public:
            react_host();
            ~react_host();
            react_host(const react_host &) = delete;
            react_host &operator=(const react_host &) = delete;

            const core::uitree &uitree() const;
            core::node_id root() const;
            ui::ctrl_scene &controls();
            void evaluate(std::string_view trusted_script);
            // The V1 host has one native window; creation-only options then become immutable.
            ui::wnd_decor take_window_decor();
            std::string_view window_title() const noexcept;
            elt::szf window_client_sz() const noexcept;
            void on_window_title(std::function<void(std::string_view)>);
            bool click(core::node_id id);
            // Debug override on a mounted native node. The next script update may replace it.
            bool set_live_prop(core::node_id id, std::string_view name, const core::prop_value &value);
            void collect_garbage();  // At a host boundary, never inside a JS callback.
            bool committing() const noexcept;
            void drain_ready_tasks();
            std::optional<std::chrono::milliseconds> next_task_delay() const;

        private:
            struct impl;
            std::unique_ptr<impl> _impl;
    };

}  // namespace elt::runtime
