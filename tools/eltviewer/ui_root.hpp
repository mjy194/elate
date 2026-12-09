#pragma once
#include <algorithm>
#include <elt/runtime/react_host.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "workbench.inc"

namespace elt::viewer {
    // All cross-context text is data: never evaluate a model as JavaScript source.
    inline std::string json_string(std::string_view text) {
        static constexpr char hex[] = "0123456789abcdef";
        std::string out{"\""};
        for (const unsigned char byte : text) {
            if (byte == '"' || byte == '\\') {
                out += '\\';
                out += static_cast<char>(byte);
            } else if (byte < 32) {
                out += "\\u00";
                out += hex[byte >> 4];
                out += hex[byte & 15];
            } else
                out += static_cast<char>(byte);
        }
        out += '"';
        return out;
    }

    class ui_root final {
        public:
            void draw(gfx::painter &p, rect area, const gfx::text_measurer *measure, std::string_view part,
                      const std::string &model, int pinned = 0, int *scroll = nullptr) {
                if (area.empty())
                    return;
                if (!_host) {
                    _host = std::make_unique<runtime::react_host>();
                    _host->on_message([this](std::string_view message) {
                        const auto pos = message.find('\n');
                        if (pos == std::string_view::npos || pos == 0 || pos > 41 || message.size() > 8192 ||
                            _actions.size() >= 64)
                            return;
                        _actions.emplace_back(message.substr(0, pos), message.substr(pos + 1));
                    });
                    const std::string script = [] {
                        std::string result;
                        for (const auto chunk : workbench_parts)
                            result.append(chunk);
                        return result;
                    }();
                    _host->evaluate(script);
                }
                if (model != _model) {
                    const bool accepted = _host->send_message("model:[" + json_string(part) + "," + model + "]");
                    if (!accepted)
                        throw std::runtime_error("Viewer component refused its model");
                    _model = model;
                }
                auto &scene = _host->controls();
                _pin = area._top + pinned;
                _scroll = 0;
                scene.layout(scroll ? rect{area._left, area._top, area._right, area._top + 32767} : area, measure);
                const gfx::clip_guard clip(p, area);
                if (!scroll) {
                    scene.paint(p);
                    return;
                }
                const auto end = bounds("scroll-end");
                _limit = std::max(0, end ? end->_bottom - area._bottom : 0);
                _scroll = *scroll = std::clamp(*scroll, 0, _limit);
                if (pinned > 0) {
                    const gfx::clip_guard header(p, {area._left, area._top, area._right, _pin});
                    scene.paint(p);
                }
                const gfx::clip_guard body(p, {area._left, _pin, area._right, area._bottom});
                gfx::scaled_painter shifted(p, 1, {0, -_scroll});
                scene.paint(shifted);
            }

            int scroll_limit() const noexcept {
                return _limit;
            }

            pt logical(pt p) const {
                if (p._y >= _pin)
                    p._y += _scroll;
                return p;
            }

            bool pointer(core::ptr_phase phase, pt position = {}) {
                return _host && dispatch(_host->controls().pointer(phase, logical(position)));
            }

            bool hover(std::optional<pt> pos) {
                return _host && _host->controls().hover(pos ? std::optional{logical(*pos)} : std::nullopt);
            }

            bool key(const core::input::key_event &key) {
                return _host && dispatch(_host->controls().key(key));
            }

            bool focus(bool active) {
                return _host && _host->controls().window_focus(active);
            }

            bool event(std::string_view name, std::string_view value = {}) {
                return _host && _host->send_message("event:[" + json_string(name) + "," + json_string(value) + "]");
            }

            std::vector<std::pair<std::string, std::string>> actions() {
                return std::exchange(_actions, {});
            }

            std::optional<rect> bounds(std::string_view tag) const {
                if (!_host || tag.empty())
                    return std::nullopt;
                for (const auto &entry : _host->controls().frame())
                    if (_host->tool_tag(entry._id) == tag) {
                        auto r = entry._bounds;
                        if (r._top >= _pin) {
                            r._top -= _scroll;
                            r._bottom -= _scroll;
                        }
                        return r;
                    }
                return std::nullopt;
            }

            // Layout regions may contain noninteractive padding; don't expand their input hit path.
            std::string region_at(pt pos, std::string_view prefix) const {
                if (_host) {
                    const auto point = logical(pos);
                    const auto &frame = _host->controls().frame();
                    for (auto it = frame.rbegin(); it != frame.rend(); ++it) {
                        if (!it->_bounds.contains(point))
                            continue;
                        const auto tag = _host->tool_tag(it->_id);
                        if (tag.starts_with(prefix))
                            return std::string(tag);
                    }
                }
                return {};
            }

            std::optional<std::pair<std::string, rect>> focused_region(std::string_view prefix) const {
                if (!_host)
                    return std::nullopt;
                const auto id = _host->controls().focused();
                if (!id)
                    return std::nullopt;
                const auto tag = _host->tool_tag(*id);
                if (tag.starts_with(prefix))
                    for (const auto &entry : _host->controls().frame())
                        if (entry._id == *id)
                            return std::pair{std::string(tag), entry._bounds};
                return std::nullopt;
            }

            std::string tag_at(pt pos) const {
                if (_host) {
                    auto id = _host->controls().hit(logical(pos));
                    while (id) {
                        const auto tag = _host->tool_tag(*id);
                        if (!tag.empty())
                            return std::string(tag);
                        const auto *state = _host->uitree().inspect(*id);
                        id = state ? state->_parent : std::nullopt;
                    }
                }
                return {};
            }

        private:
            bool dispatch(ui::input_result result) {
                if (result._click)
                    _host->click(*result._click);
                if (result._change)
                    _host->controls().dispatch_value(*result._change);
                _host->drain_ready_tasks();
                return result._handled;
            }

            std::unique_ptr<runtime::react_host> _host;
            std::string _model;
            int _pin{}, _scroll{}, _limit{};
            std::vector<std::pair<std::string, std::string>> _actions;
    };
}  // namespace elt::viewer
