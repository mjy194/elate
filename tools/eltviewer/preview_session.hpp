#pragma once

#include <algorithm>
#include <chrono>
#include <elt/runtime/react_host.hpp>
#include <elt/runtime/react_view.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "jsx_builder.hpp"

namespace elt::viewer {

    // Lifetime and build state for the currently inspected bundle. UI policy
    // such as selection resets and status presentation stays in inspector.
    struct preview_session {
            explicit preview_session(std::filesystem::path source) : _input(std::move(source)) {}

            struct update {
                    std::unique_ptr<runtime::react_host> _host;
                    std::string _error;
                    bool _building{};
            };

            update load() {
                if (_input.empty())
                    return {};
                if (is_jsx_source(_input)) {
                    _jsx_pending.reset();
                    if (_jsx && _jsx->active())
                        _jsx->rebuild();
                    else
                        _jsx = std::make_unique<jsx_builder>(_input);
                    _jsx_poll = clock::now();
                    return {{}, {}, true};
                }
                return {candidate(read_bundle(_input)), {}, false};
            }

            update poll() {
                using namespace std::chrono_literals;
                if ((!_jsx || (!_jsx->needs_poll() && !_jsx_pending)) || clock::now() < _jsx_poll)
                    return {};
                _jsx_poll = clock::now() + 50ms;
                try {
                    if (auto result = _jsx->poll()) {
                        _jsx_pending.reset();
                        if (!result->_graph)
                            return {{}, "JSX build: " + result->_msg, false};
                        _jsx_pending = std::make_unique<runtime::react_host>();
                        _jsx_pending->enable_inspection();
                        _jsx_pending->evaluate_modules(std::move(*result->_graph));
                        _jsx_mount_deadline = clock::now() + 2s;
                    }
                    if (!_jsx_pending)
                        return {};
                    _jsx_pending->drain_ready_tasks();
                    if (_jsx_pending->committing())
                        throw std::runtime_error("Bundle left a React commit open");
                    const auto *root = _jsx_pending->uitree().inspect(_jsx_pending->root());
                    if (_jsx_pending->has_inspection_tree() || (root && !root->_children.empty()))
                        return {std::exchange(_jsx_pending, std::unique_ptr<runtime::react_host>{}), {}, false};
                    if (!_jsx_pending->next_task_delay() || clock::now() >= _jsx_mount_deadline)
                        throw std::runtime_error(
                            "No Elate view mounted. Call render(...) from elate/react in the entry.");
                    return {};
                } catch (const std::exception &error) {
                    _jsx_pending.reset();
                    return {{}, "JSX preview: " + std::string(error.what()), false};
                }
            }

            std::optional<std::chrono::milliseconds> next_poll() const {
                using namespace std::chrono;
                if ((!_jsx || (!_jsx->needs_poll() && !_jsx_pending)))
                    return std::nullopt;
                return std::max(milliseconds::zero(), ceil<milliseconds>(_jsx_poll - clock::now()));
            }

        protected:
            static std::string read_bundle(const std::filesystem::path &path) {
                std::ifstream input(path, std::ios::binary | std::ios::ate);
                if (!input)
                    throw std::runtime_error("Cannot open bundle");
                const auto n = input.tellg();
                if (n < 0 || n > 16 * 1024 * 1024)
                    throw std::runtime_error("Invalid bundle size (limit: 16 MiB)");
                std::string code(static_cast<std::size_t>(n), '\0');
                input.seekg(0);
                if (!input.read(code.data(), n))
                    throw std::runtime_error("Cannot read bundle");
                return code;
            }

            static std::unique_ptr<runtime::react_host> candidate(std::string_view source) {
                auto result = std::make_unique<runtime::react_host>();
                result->enable_inspection();
                result->evaluate(source);
                if (result->committing())
                    throw std::runtime_error("Bundle left a React commit open");
                return result;
            }

            using clock = std::chrono::steady_clock;

            std::filesystem::path _input, _bundle;
            runtime::react_view _view;
            std::unique_ptr<runtime::react_host> _jsx_pending;
            std::unique_ptr<jsx_builder> _jsx;
            clock::time_point _jsx_poll{}, _jsx_mount_deadline{};
            bool _building{}, _failed{}, _status_error{};
            std::string _status;
    };

}  // namespace elt::viewer
