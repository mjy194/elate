// Included inside inspector. The model is read-only; mutations only accept current-selection tokens.
std::string style_token() const {
    return std::to_string(_scene_epoch) + "/" +
           (_selected ? std::to_string(static_cast<std::uint64_t>(*_selected)) : "-");
}

std::pair<std::string, std::string> declaration_indicators() const {
    const auto hovered = _open && _pointer && !_color && style_view().contains(*_pointer)
                             ? _styles_ui.region_at(*_pointer, "declaration-")
                             : std::string{};
    if (_style_focus && _style_keyboard && _open && !_color && _pane == pane::styles) {
        if (const auto region = _styles_ui.focused_region("toggle-")) {
            const auto &[tag, r] = *region;
            return {hovered, "[" + std::to_string(r._left - _details._left - 1) + "," +
                                 std::to_string(r._top - _details._top) + "," + json_string(tag.substr(7)) + "]"};
        }
    }
    return {hovered, "null"};
}

std::string style_model() const {
    const bool selected = _selected && _host && !committing() && inspect(*_selected);
    const auto native = selected ? property_target(*_selected) : std::nullopt;
    const bool editable = native && *native != _host->root();
    const auto flag = [](bool v) {
        return v ? "true" : "false";
    };
    std::string model =
        "{\"token\":" + json_string(style_token()) + ",\"selected\":" + flag(selected) +
        ",\"editable\":" + flag(editable) + ",\"tab\":" + json_string(_pane == pane::computed ? "Computed" : "Styles") +
        ",\"ack\":" + std::to_string(_style_ack) + ",\"error\":" + json_string(_style_error) +
        ",\"color\":" + flag(_color.has_value()) + ",\"colorName\":" + json_string(_color ? _color->_name : "") +
        ",\"label\":" + json_string(selected ? inspect(*_selected)->_name : "") +
        ",\"hoverRow\":" + json_string(_style_indicators.first) + ",\"focusBox\":" + _style_indicators.second +
        ",\"declarationWidth\":" + std::to_string(std::max(0, _details.width() - 1 - 24)) +
        ",\"box\":" + (selected ? box_json(*_selected) : "null") +
        ",\"sources\":" + json_string(editable ? _host->style_sources(*native) : std::string_view{}) + ",\"props\":[";
    bool first = true;
    if (editable)
        for (const auto &prop : _host->live_properties(*native)) {
            if (!first)
                model += ',';
            first = false;
            const auto kind = prop._kind == core::prop_kind::color     ? "color"
                              : prop._kind == core::prop_kind::boolean ? "bool"
                                                                       : "value";
            model += "{\"name\":" + json_string(prop._name) + ",\"kind\":" + json_string(kind) +
                     ",\"value\":" + json_string(prop_text(prop)) +
                     ",\"colorName\":" + json_string(_color ? _color->_name : "") +
                     ",\"label\":" + json_string(property_label(*native, prop)) +
                     ",\"visible\":" + flag(displayed_prop(prop)) + ",\"modified\":" + flag(prop._modified);
            if (auto it = _disabled_overrides.find({*native, std::string(prop._name)});
                it != _disabled_overrides.end()) {
                auto saved = prop;
                saved._value = it->second;
                model += ",\"disabled\":" + json_string(prop_text(saved));
            }
            model += "}";
        }
    model += "],\"computed\":[";
    first = true;
    if (selected && _pane == pane::computed)
        for (const auto &[key, value] : computed_rows(*_selected)) {
            if (!first)
                model += ',';
            first = false;
            model += "[" + json_string(key) + "," + json_string(value) + "]";
        }
    return model + "]}";
}

void style_actions() {
    for (const auto &[command, payload] : _styles_ui.actions()) {
        const auto split = payload.find('\n');
        if (split == std::string::npos || std::string_view(payload).substr(0, split) != style_token())
            continue;
        const auto arg = std::string_view(payload).substr(split + 1);
        if (command == "tab") {
            if (arg != "Styles" && arg != "Computed")
                continue;
            close_color(false);
            _pane = arg == "Styles" ? pane::styles : pane::computed;
            _style_offset = 0;
            _style_error.clear();
            continue;
        }
        if (!_host || !_selected || committing())
            continue;
        const auto id = property_target(*_selected);
        if (!id || *id == _host->root())
            continue;
        const auto props = _host->live_properties(*id);
        if (command == "delete" || command == "toggle") {
            _host->change_style_source(*id, command + ":" + std::string(arg));
            _style_error.clear();
            continue;
        }
        if (command == "setEdge") {
            if (_host->change_style_source(*id, "edge:" + std::string(arg))) {
                _style_error.clear();
                ++_style_ack;
            } else
                _style_error = "Invalid edge length or stale declaration";
            continue;
        }
        if (command == "reset") {
            for (const auto &p : props)
                if (p._modified)
                    _host->reset_live_prop(*id, p._name);
            std::erase_if(_disabled_overrides, [&](const auto &pair) {
                return pair.first.first == *id;
            });
            _host->change_style_source(*id, "reset");
            _style_error.clear();
            ++_style_ack;
            continue;
        }
        const auto separator = arg.find('\n');
        const auto name = arg.substr(0, separator);
        const auto it = std::find_if(props.begin(), props.end(), [&](const auto &p) {
            return p._name == name;
        });
        if (it == props.end())
            continue;
        const auto key = std::pair{*id, std::string(name)};
        if (command == "color" && it->_kind == core::prop_kind::color) {
            open_color(*id, *it);
            _style_error.clear();
        } else if (command == "overrideDelete") {
            if (it->_modified)
                _host->reset_live_prop(*id, name);
            _disabled_overrides.erase(key);
            _style_error.clear();
        } else if (command == "overrideToggle") {
            if (it->_modified) {
                const auto saved = it->_value;
                if (_host->reset_live_prop(*id, name))
                    _disabled_overrides.insert_or_assign(key, saved);
            } else if (auto saved = _disabled_overrides.find(key);
                       saved != _disabled_overrides.end() && _host->set_live_prop(*id, name, saved->second))
                _disabled_overrides.erase(saved);
        } else if (command == "set" && separator != arg.npos) {
            const property_edit edit{*id, std::string(name), std::string(arg.substr(separator + 1)), it->_kind};
            const auto value = parse_property(edit);
            // Source-aware spacing and its individual edges share the same cascade.
            // A pre-source bundle cannot interpret this command; retain native editing for it.
            bool accepted = false;
            if (value) {
                if (it->_kind == core::prop_kind::spacing) {
                    const auto *edges = std::get_if<insets>(&*value);
                    const auto text = edges ? core::format_spacing(*edges) : std::to_string(std::get<int>(*value));
                    accepted = _host->change_style_source(*id, "spacing:" + std::string(name) + "\n" + text);
                }
                if (!accepted)
                    accepted = _host->set_live_prop(*id, name, *value);
            }
            if (accepted) {
                _disabled_overrides.erase(key);
                _style_error.clear();
                ++_style_ack;
            } else
                _style_error = "Invalid " + std::string(name) + ": " + edit._draft.substr(0, 64);
        }
    }
}

bool styles_pointer(const ev::ptr &event, elt::pt pos) {
    using phase = ev::ptr_phase;
    if (event._btn != ev::btn::none && event._btn != ev::btn::left)
        return false;
    const bool inside = _open && _details.contains(pos);
    if (event._phase == phase::down && !inside)
        _style_focus = false;
    if ((event._phase == phase::down && splitter().contains(pos)) || _split_drag ||
        (_preview_press && !_style_capture) || (_panel_press && !_style_capture))
        return false;
    if (_style_indicators != declaration_indicators() || _styles_ui.hover(inside ? std::optional{pos} : std::nullopt))
        _window.req_redraw();
    if (event._phase == phase::cancel) {
        if (_style_capture)
            _styles_ui.pointer(core::ptr_phase::cancel);
        _style_capture = false;
        return false;
    }
    if (!inside && !_style_capture)
        return false;
    if (event._phase == phase::down) {
        _style_keyboard = false;
        _style_capture = _style_focus = true;
        _tree_focus = _search_focus = false;
        _styles_ui.focus(true);
    }
    if (event._phase == phase::move && !_style_capture)
        return inside;
    const auto p = event._phase == phase::down ? core::ptr_phase::down
                   : event._phase == phase::up ? core::ptr_phase::up
                                               : core::ptr_phase::move;
    if (p == core::ptr_phase::up)
        _style_capture = false;
    _styles_ui.pointer(p, pos);
    style_actions();
    _window.req_redraw();
    return true;
}

void draw_details(gfx::painter &p) {
    if (_details.empty())
        return;
    p.fill(_details, paper);
    p.fill({_details._left, _details._top, _details._left + 1, _details._bottom}, line);
    auto area = _details;
    ++area._left;
    const measurer measure(_window, _scale);
    _style_indicators = declaration_indicators();
    _styles_ui.draw(p, area, &measure, "styles", style_model(), tabs_h, &_style_offset);
    // Resizing, scrolling or replacing the selection may move the focused declaration without a pointer event.
    if (_style_indicators != declaration_indicators())
        _window.req_redraw();
    if (_scroll_to_picker && _color) {
        _scroll_to_picker = false;
        if (const auto r = _styles_ui.bounds("picker-anchor")) {
            const int movement = std::min(r->_top - style_view()._top, r->_bottom - style_view()._bottom);
            _style_offset = std::clamp(_style_offset + std::max(0, movement), 0, _styles_ui.scroll_limit());
            _window.req_redraw();
        }
    }
}

std::optional<elt::rect> box_model_hover_rect() const {
    if (!_open || !_host || !_selected || _color || committing())
        return std::nullopt;
    if (auto r = _styles_ui.bounds("box-model")) {
        *r = r->intersect(style_view());
        if (!r->empty())
            return r;
    }
    return std::nullopt;
}
