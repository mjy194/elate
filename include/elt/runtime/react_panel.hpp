#pragma once

#include <chrono>
#include <elt/runtime/react_host.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace elt::runtime {

    // Shared input/result wiring for a React-backed native control scene.
    // It keeps callbacks outside ctrl_scene virtual methods and drains JS work
    // after a native intent has been committed.
    class react_scene_adapter final {
        public:
            explicit react_scene_adapter(react_host &host) noexcept : _host(host) {}

            bool pointer(ui::ptr_phase phase, elt::pt position = {});
            bool hover(std::optional<elt::pt> position);
            bool key(const core::input::key_event &event);
            bool focus(bool active);

            bool dispatch(ui::input_result result);

        private:
            react_host &_host;
    };

    // A reusable React panel surface. The panel owns a host, model framing,
    // scrolling and native scene routing, while callers own model semantics.
    class react_panel final {
        public:
            using script_factory = std::function<std::string()>;

            explicit react_panel(script_factory script = nullptr);
            ~react_panel();
            react_panel(const react_panel &) = delete;
            react_panel &operator=(const react_panel &) = delete;

            void draw(gfx::painter &, elt::rect area, const gfx::text_measurer *, std::string_view part,
                      std::string_view model, int pinned = 0, int *scroll = nullptr);

            int scroll_limit() const noexcept;
            elt::pt logical(elt::pt) const;
            bool pointer(ui::ptr_phase, elt::pt position = {});
            bool hover(std::optional<elt::pt>);
            bool key(const core::input::key_event &);
            bool focus(bool active);
            bool event(std::string_view name, std::string_view value = {});

            void drain_ready_tasks();
            std::optional<std::chrono::milliseconds> next_task_delay() const;

            std::vector<std::pair<std::string, std::string>> actions();
            std::optional<elt::rect> bounds(std::string_view tag) const;
            std::string region_at(elt::pt, std::string_view prefix) const;
            std::optional<std::pair<std::string, elt::rect>> focused_region(std::string_view prefix) const;
            std::string tag_at(elt::pt) const;

            react_host *host() noexcept {
                return _host.get();
            }

            const react_host *host() const noexcept {
                return _host.get();
            }

        private:
            void ensure_host();

            script_factory _script{};
            std::unique_ptr<react_host> _host;
            std::unique_ptr<react_scene_adapter> _scene;
            std::string _model;
            int _pin{}, _scroll{}, _limit{};
            std::vector<std::pair<std::string, std::string>> _actions;
    };

}  // namespace elt::runtime
