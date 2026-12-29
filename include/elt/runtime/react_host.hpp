#pragma once

#include <chrono>
#include <elt/build/bundle.hpp>
#include <elt/core/uitree.hpp>
#include <elt/runtime/react_source.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/input_router.hpp>
#include <elt/ui/wnd_types.hpp>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace elt::runtime {

    struct react_inspect_prop {
            std::string _name;
            std::string _value;
    };

    struct react_inspect_node {
            int _id;
            int _parent;  // Zero means a React root child.
            std::string _name;
            std::optional<core::node_id> _native;
            std::vector<react_inspect_prop> _props;
            std::optional<react_source_location> _source{};
    };

    struct react_window_record {
            core::node_id _node;
            std::optional<core::node_id> _parent_window;
            std::string _title;
            std::string _mode{"embedded"};
            std::uint64_t _generation{};
            bool _closed{};
    };

    struct live_property {
            std::string_view _name;
            core::prop_kind _kind;
            core::prop_value _value;
            bool _modified;
            bool _is_default;
            bool _style;
            bool _authored;  // A source declaration exists even when its value is the native default.
    };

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
            ui::input_router &input();
            void evaluate(std::string_view trusted_script);
            void evaluate_modules(build::mod_graph trusted_modules);
            // The V1 host has one native window; creation-only options then become immutable.
            ui::wnd_decor take_window_decor();
            std::string_view window_title() const noexcept;
            elt::szf window_client_sz() const noexcept;
            float window_ui_scale() const noexcept;
            void on_window_title(std::function<void(std::string_view)>);
            void on_ui_scale(std::function<void(float)>);
            bool click(core::node_id id);
            // Opt-in, per-instance channel. Unconfigured apps have no native messaging or desktop permissions.
            // Outgoing callbacks must not destroy or re-enter this host; process returned actions after dispatch.
            void on_message(std::function<void(std::string_view)>);
            bool send_message(std::string_view);
            std::string_view tool_tag(core::node_id id) const noexcept;
            // Enable before evaluating a bundle. No React inspector hook is installed by default.
            void enable_inspection();
            bool has_inspection_tree() const noexcept;
            std::span<const react_inspect_node> inspection_tree() const noexcept;
            std::span<const react_window_record> window_records() const noexcept;
            std::unique_ptr<ui::ctrl_scene> create_window_scene(core::node_id node) const;
            // The host and its nested scene must outlive the router, including its JS key callback.
            std::unique_ptr<ui::input_router> create_window_input(const ui::ctrl_scene &scene);
            // Accepts a native close request and suppresses this declared Window until its mode changes.
            bool close_window(core::node_id node);
            std::uint64_t inspection_revision() const noexcept;
            std::uint64_t style_revision() const noexcept;
            const react_source_file *inspection_source(int file) const noexcept;
            std::vector<live_property> live_properties(core::node_id id) const;
            // Read-only source trace and transient, per-node cascade controls; no file writes.
            std::string_view style_sources(core::node_id id) const noexcept;
            bool change_style_source(core::node_id id, std::string_view command);
            bool live_prop_modified(core::node_id id, std::string_view name) const;
            bool reset_live_prop(core::node_id id, std::string_view name);
            // A preview edit survives stylesheet/theme resolution and unchanged JSX declarations.
            // Reset picks up the latest resolved value; a new JSX declaration supersedes the edit.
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
