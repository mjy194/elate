// Members of the Viewer controller. The inspected app and this React panel have separate
// runtimes; only immutable presentation data and checked intents cross that boundary.
const runtime::react_source_location *selected_source() const {
    const auto *node = _selected ? inspect(*_selected) : nullptr;
    return node && node->_source ? &*node->_source : nullptr;
}

int source_rows() const {
    return std::clamp((_tree.height() - 32) / 20, 1, 256);
}

void move_source(int lines, int columns) {
    const auto *loc = selected_source();
    const auto *file = loc && _host ? _host->inspection_source(loc->_file) : nullptr;
    if (!file) {
        _source_node.reset();
        return;
    }
    _source_first =
        std::clamp(_source_first + lines, 1, std::max(1, static_cast<int>(file->_starts.size()) - source_rows() + 1));
    _source_column = std::clamp(_source_column + columns, 0, static_cast<int>(file->_text.size()));
}

void open_source(inspect_id id) {
    if (!_selected || id != *_selected || !_host || !selected_source())
        return;
    _source_node = id;
    _search_focus = false;
    _tree_focus = true;
    _hover.reset();
    const auto *loc = selected_source();
    _source_site = {loc->_file, loc->_line, loc->_column};
    _source_first = loc->_line - source_rows() / 3;
    _source_column = std::max(0, loc->_column - 1 - std::max(4, (_tree.width() - 55) / 14));
    move_source(0, 0);
}

// Tree arrows select the inspected node, independently of tabbing through toolbar controls.
bool _elements_tab_focus{};

bool elements_key(const core::input::key_event &input) {
    if (!_open || !_tree_focus || _search_focus)
        return false;
    using enum key_code;
    const bool downstroke = input._phase == core::input::key_phase::down;
    if (downstroke) {
        if (input._code == tab)
            _elements_tab_focus = true;
        else if (input._code != space && input._code != enter)
            _elements_tab_focus = false;
    }
    if (_source_node) {
        if (downstroke) {
            switch (input._code) {
                case escape:
                case backspace:
                    _source_node.reset();
                    break;
                case up:
                    move_source(-1, 0);
                    break;
                case down:
                    move_source(1, 0);
                    break;
                case page_up:
                    move_source(-source_rows(), 0);
                    break;
                case page_down:
                    move_source(source_rows(), 0);
                    break;
                case left:
                    move_source(0, -8);
                    break;
                case right:
                    move_source(0, 8);
                    break;
                case home:
                    move_source(-32768, -262144);
                    break;
                case end:
                    move_source(32768, 0);
                    break;
                default:
                    break;
            }
        }
        if (_source_node && (input._code == tab || input._code == enter || input._code == space)) {
            _elements_ui.key(input);
            elements_actions();
        }
        _window.req_redraw();
        return true;
    }
    if (input._code == enter && input._mods._ctrl && _selected) {
        if (downstroke && !input._repeat)
            open_source(*_selected);
        _window.req_redraw();
        return true;
    }
    if (input._code == tab || input._code == enter || input._code == space) {
        // A previously clicked native button can still own focus. Once the tree cursor moves,
        // Space/Enter must not revive its old node. Ctrl+Enter targets the current selection above.
        if (input._code != tab && !_elements_tab_focus)
            return true;
        const bool handled = _elements_ui.key(input);
        elements_actions();
        if (handled)
            _window.req_redraw();
        return handled;
    }
    return false;
}

void elements_actions() {
    for (const auto &[name, value] : _elements_ui.actions()) {
        const auto prefix = std::to_string(_elements_epoch) + ":";
        if (!value.starts_with(prefix))
            continue;
        if (name == "back") {
            _source_node.reset();
        } else if (name == "search") {
            _search_focus = true;
        } else if (name == "pick") {
            _pick = !_pick;
            _hover.reset();
        } else {
            std::uint64_t number{};
            const auto *begin = value.data() + prefix.size(), *end = value.data() + value.size();
            const auto [stop, error_code] = std::from_chars(begin, end, number);
            if (stop != end || error_code != std::errc{})
                continue;
            const auto id = static_cast<inspect_id>(number);
            if (!inspect(id) || !_host || committing())
                continue;
            if (name == "select")
                select(id);
            else if (name == "branch")
                toggle_branch(id);
            else if (name == "source")
                open_source(id);
        }
    }
}

bool elements_pointer(const ev::ptr &event, elt::pt pos) {
    const auto phase = event._phase;
    const bool inside = _open && _tree.contains(pos) && !_title_menu && !splitter().contains(pos);
    if (!_elements_press && (!inside || _panel_press || _preview_press))
        return false;
    if (phase == ev::ptr_phase::move)
        update_hover(pos);
    const auto now = phase == ev::ptr_phase::down ? core::ptr_phase::down
                     : phase == ev::ptr_phase::up ? core::ptr_phase::up
                                                  : core::ptr_phase::move;
    if (phase == ev::ptr_phase::down) {
        _elements_tab_focus = false;
        _elements_press = true;
        _tree_focus = true;
        _search_focus = false;
        blur_title();
        preview_hover(std::nullopt);
    }
    const bool changed = _elements_ui.hover(inside ? std::optional{pos} : std::nullopt);
    const bool dispatched = _elements_press && _elements_ui.pointer(now, pos);
    if (phase == ev::ptr_phase::up)
        _elements_press = false;
    elements_actions();
    if (changed || dispatched || phase != ev::ptr_phase::move)
        _window.req_redraw();
    return true;
}

std::string elements_model() const {
    const auto num = [](auto n) {
        return std::to_string(n);
    };
    const auto yes = [](bool b) -> std::string {
        return b ? "true" : "false";
    };
    std::string out = "{\"width\":" + num(_tree.width()) + ",\"height\":" + num(_tree.height()) +
                      ",\"epoch\":" + json_string(num(_elements_epoch)) +
                      ",\"selected\":" + json_string(_selected ? num(static_cast<std::uint64_t>(*_selected)) : "") +
                      ",\"search\":" + json_string(_search) + ",\"searchFocus\":" + yes(_search_focus) +
                      ",\"react\":" + yes(_react) + ",\"pick\":" + yes(_pick);
    const auto *location = selected_source();
    const auto *file = location && _host ? _host->inspection_source(location->_file) : nullptr;
    if (file) {
        out += ",\"file\":" + json_string(file->_path + ":" + num(location->_line) + ":" + num(location->_column));
        if (_source_node && _source_node == _selected) {
            const int max_first = std::max(1, static_cast<int>(file->_starts.size()) - source_rows() + 1);
            const auto first = std::clamp(_source_first, 1, max_first);
            out += ",\"source\":true,\"line\":" + num(location->_line) + ",\"lines\":[";
            for (int i = first; i < first + source_rows() && i <= static_cast<int>(file->_starts.size()); ++i) {
                if (i != first)
                    out += ',';
                out += '[' + num(i) + ',' +
                       json_string(
                           source_slice(file->line(i), _source_column, std::clamp(_tree.width() / 4 + 20, 32, 1024))) +
                       ']';
            }
            return out + "]}";
        }
    }
    const auto n = static_cast<int>(_rows.size()), v = visible();
    const int track = std::min(v, 256) * row_h;
    const int thumb = v > 0 && v < n ? std::max(12, static_cast<int>(1LL * track * v / n)) : 0;
    const int top = thumb ? static_cast<int>(1LL * (track - thumb) * _scroll / (n - v)) : 0;
    out += ",\"track\":" + num(track) + ",\"thumb\":" + num(thumb) + ",\"thumbTop\":" + num(top) + ",\"rows\":[";
    std::map<std::string, int, std::less<>> widths;
    const auto measure = [&](std::string_view s) {
        if (!widths.contains(s))
            widths.emplace(std::string{s}, _window.measure_text(s, code, _scale)._size._w);
    };
    for (const auto *s : {"<", ">", " />", "=", " …", "…", "== $0"})
        measure(s);
    if (_host && !committing()) {
        for (int i = _scroll; i < n && i < _scroll + std::min(256, v); ++i) {
            const auto &row = _rows[i];
            const auto &node = _nodes.at(row._id);
            const auto *native = node._native ? _host->uitree().inspect(*node._native) : nullptr;
            const auto text = native ? jsx_text(source_slice(native->_text, 0, 256)) : std::string{};
            if (i != _scroll)
                out += ',';
            out += "{\"id\":" + json_string(num(static_cast<std::uint64_t>(row._id))) +
                   ",\"name\":" + json_string(node._name) + ",\"text\":" + json_string(text) +
                   ",\"indent\":" + num(indent(row)) + ",\"end\":" + yes(row._closing) +
                   ",\"hot\":" + yes(!row._closing && _hover == row._id) +
                   ",\"sel\":" + yes(!row._closing && _selected == row._id) + ",\"native\":" + yes(native != nullptr) +
                   ",\"enabled\":" + yes(native && native->_enabled) + ",\"branch\":" + yes(!node._children.empty()) +
                   ",\"open\":" + yes(!_search.empty() || branch_expanded(row._id, row._depth)) + ",\"props\":[";
            measure(node._name);
            measure("</" + node._name + ">");
            measure(text);
            bool some = false;
            for (const auto &prop : node._props) {
                if (some)
                    out += ',';
                some = true;
                out += '[' + json_string(prop._name) + ',' + json_string(prop._value) + ']';
                measure(" " + prop._name);
                measure(prop._value.starts_with('"')                               ? prop._value
                        : prop._value == "[function]" || prop._value == "[object]" ? "{…}"
                                                                                   : "{" + prop._value + "}");
            }
            out += "]}";
        }
    }
    out += "],\"widths\":{";
    bool some = false;
    for (const auto &[key, value] : widths) {
        if (some)
            out += ',';
        some = true;
        out += json_string(key) + ':' + num(value);
    }
    return out + "}}";
}

void draw_elements(gfx::painter &p) {
    if (!_tree.empty()) {
        const measurer measure(_window, _scale);
        _elements_ui.draw(p, _tree, &measure, "elements", elements_model());
    }
    draw_details(p);
}
