#include <algorithm>
#include <elt/gfx/painter.hpp>
#include <elt/runtime/react_panel.hpp>
#include <stdexcept>

namespace elt::runtime {
    namespace {
        std::string json_string(std::string_view text) {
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
    }  // namespace

    bool react_scene_adapter::dispatch(ui::input_result result) {
        if (result._click)
            static_cast<void>(_host.click(*result._click));
        if (result._change) {
            _host.controls().dispatch_value(*result._change);
            _host.drain_ready_tasks();
        }
        return result._handled || result._click.has_value() || result._change.has_value();
    }

    bool react_scene_adapter::pointer(ui::ptr_phase phase, elt::pt position) {
        return dispatch(_host.controls().pointer(phase, position));
    }

    bool react_scene_adapter::hover(std::optional<elt::pt> position) {
        return _host.controls().hover(position);
    }

    bool react_scene_adapter::key(const core::input::key_event &event) {
        return dispatch(_host.controls().key(event));
    }

    bool react_scene_adapter::focus(bool active) {
        return _host.controls().window_focus(active);
    }

    react_panel::react_panel(script_factory script) : _script(script) {}

    react_panel::~react_panel() = default;

    void react_panel::ensure_host() {
        if (_host)
            return;
        if (!_script)
            throw std::runtime_error("React panel has no bundle factory");
        _host = std::make_unique<react_host>();
        _scene = std::make_unique<react_scene_adapter>(*_host);
        _host->on_message([this](std::string_view message) {
            const auto pos = message.find('\n');
            if (pos == std::string_view::npos || pos == 0 || pos > 41 || message.size() > 8192 || _actions.size() >= 64)
                return;
            _actions.emplace_back(message.substr(0, pos), message.substr(pos + 1));
        });
        _host->evaluate(_script());
    }

    void react_panel::draw(gfx::painter &painter, elt::rect area, const gfx::text_measurer *measure,
                           std::string_view part, std::string_view model, int pinned, int *scroll) {
        if (area.empty())
            return;
        ensure_host();
        if (model != _model) {
            if (!_host->send_message("model:[" + json_string(part) + "," + std::string(model) + "]"))
                throw std::runtime_error("React panel refused its model");
            _model = model;
        }
        auto &scene = _host->controls();
        _pin = area._top + pinned;
        _scroll = 0;
        scene.layout(scroll ? elt::rect{area._left, area._top, area._right, area._top + 32767} : area, measure);
        const gfx::clip_guard clip(painter, area);
        if (!scroll) {
            scene.paint(painter);
            return;
        }
        const auto end = bounds("scroll-end");
        _limit = std::max(0, end ? end->_bottom - area._bottom : 0);
        _scroll = *scroll = std::clamp(*scroll, 0, _limit);
        if (pinned > 0) {
            const gfx::clip_guard header(painter, {area._left, area._top, area._right, _pin});
            scene.paint(painter);
        }
        const gfx::clip_guard body(painter, {area._left, _pin, area._right, area._bottom});
        gfx::scaled_painter shifted(painter, 1, {0, -_scroll});
        scene.paint(shifted);
    }

    int react_panel::scroll_limit() const noexcept {
        return _limit;
    }

    elt::pt react_panel::logical(elt::pt position) const {
        if (position._y >= _pin)
            position._y += _scroll;
        return position;
    }

    bool react_panel::pointer(ui::ptr_phase phase, elt::pt position) {
        return _scene && _scene->pointer(phase, logical(position));
    }

    bool react_panel::hover(std::optional<elt::pt> position) {
        return _scene && _scene->hover(position ? std::optional{logical(*position)} : std::nullopt);
    }

    bool react_panel::key(const core::input::key_event &event) {
        return _scene && _scene->key(event);
    }

    bool react_panel::focus(bool active) {
        return _scene && _scene->focus(active);
    }

    bool react_panel::event(std::string_view name, std::string_view value) {
        return _host && _host->send_message("event:[" + json_string(name) + "," + json_string(value) + "]");
    }

    void react_panel::drain_ready_tasks() {
        if (_host)
            _host->drain_ready_tasks();
    }

    std::optional<std::chrono::milliseconds> react_panel::next_task_delay() const {
        return _host ? _host->next_task_delay() : std::nullopt;
    }

    std::vector<std::pair<std::string, std::string>> react_panel::actions() {
        return std::exchange(_actions, {});
    }

    std::optional<elt::rect> react_panel::bounds(std::string_view tag) const {
        if (!_host || tag.empty())
            return std::nullopt;
        for (const auto &entry : _host->controls().frame())
            if (_host->tool_tag(entry._id) == tag) {
                auto result = entry._bounds;
                if (result._top >= _pin) {
                    result._top -= _scroll;
                    result._bottom -= _scroll;
                }
                return result;
            }
        return std::nullopt;
    }

    std::string react_panel::region_at(elt::pt position, std::string_view prefix) const {
        if (_host) {
            const auto point = logical(position);
            for (auto it = _host->controls().frame().rbegin(); it != _host->controls().frame().rend(); ++it) {
                if (!it->_bounds.contains(point))
                    continue;
                const auto tag = _host->tool_tag(it->_id);
                if (tag.starts_with(prefix))
                    return std::string(tag);
            }
        }
        return {};
    }

    std::optional<std::pair<std::string, elt::rect>> react_panel::focused_region(std::string_view prefix) const {
        if (!_host)
            return std::nullopt;
        const auto id = _host->controls().focused();
        if (!id)
            return std::nullopt;
        const auto tag = _host->tool_tag(*id);
        if (!tag.starts_with(prefix))
            return std::nullopt;
        for (const auto &entry : _host->controls().frame())
            if (entry._id == *id)
                return std::pair{std::string(tag), entry._bounds};
        return std::nullopt;
    }

    std::string react_panel::tag_at(elt::pt position) const {
        if (_host) {
            auto id = _host->controls().hit(logical(position));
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

}  // namespace elt::runtime
