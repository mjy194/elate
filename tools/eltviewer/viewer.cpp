#include "viewer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <elt/runtime/desktop.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/layout/column.hpp>
#include <elt/wnd.hpp>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace elt::viewer {
    namespace {
        namespace ev = ui::event::wnd;
        using core::node_id;
        using core::input::key_code;
        constexpr int bar = 35, row_h = 23, tree_y = 39, footer_h = 26, crumbs_h = 26, tabs_h = 34;
        constexpr gfx::color chrome{32, 33, 36}, panel{41, 42, 45}, raised{52, 53, 57}, line{66, 69, 74},
            ink{232, 234, 237}, muted{168, 171, 177}, cyan{154, 196, 255}, accent{138, 180, 248}, choice{52, 79, 121},
            paper{255, 255, 255}, lilac{216, 166, 231}, green{163, 216, 171}, amber{244, 195, 118},
            error{255, 155, 152};
        constexpr gfx::font_desc small{12}, regular{13}, label{12, gfx::font_weight::bold};
        enum class pane { styles, computed, layout };
        constexpr std::array<std::string_view, 3> pane_names{"Styles", "Computed", "Layout"};

        elt::rect inset(elt::rect area, int x, int y) {
            return {area._left + x, area._top + y, area._right - x, area._bottom - y};
        }

        void caption(gfx::painter &p, elt::rect box, std::string_view text, gfx::color color = ink,
                     gfx::font_desc font = regular, gfx::text_align align = gfx::text_align::left) {
            if (!box.empty()) {
                const gfx::clip_guard clip(p, box);
                p.draw_text(box, text, color, align, font);
            }
        }

        std::string dims(int width, int height) {
            return std::to_string(width) + " x " + std::to_string(height);
        }

        enum class prop { padding, gap };

        std::string_view prop_name(prop field) {
            return field == prop::padding ? "padding" : "gap";
        }

        struct numeric_edit {
                node_id _id;
                prop _field;
                std::string _draft;
                bool _replace{true};
        };

        std::string load_bundle(const std::filesystem::path &path) {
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

        const char *kind(core::node_kind value) {
            using enum core::node_kind;
            switch (value) {
                case view:
                    return "view";
                case text:
                    return "text";
                case button:
                    return "button";
                case column:
                    return "column";
                case row:
                    return "row";
                case grid:
                    return "grid";
                case slider:
                    return "slider";
            }
            return "control";
        }

        struct tree_row {
                node_id _id;
                int _depth;
        };

        class measurer final : public gfx::text_measurer {
            public:
                explicit measurer(const wnd &window) : _window(window) {}

                gfx::text_metrics measure_text(std::string_view text, gfx::font_desc font) const override {
                    return _window.measure_text(text, font, _window.scale());
                }

            private:
                const wnd &_window;
        };

        class inspector {
            public:
                inspector(wnd &window, const std::filesystem::path &bundle) : _window(window), _bundle(bundle) {
                    load();
                }

                void load() {
                    if (_bundle.empty())
                        return;
                    try {
                        auto fresh = std::make_unique<runtime::react_host>();
                        fresh->evaluate(load_bundle(_bundle));
                        if (fresh->committing())
                            throw std::runtime_error("Bundle left a React commit open");
                        static_cast<void>(fresh->take_window_decor());
                        _host = std::move(fresh);
                        _selected.reset();
                        _hover.reset();
                        _edit.reset();
                        _collapsed.clear();
                        _tree_focus = false;
                        _pick = false;
                        _scroll = 0;
                        _wheel_rows = 0;
                        _failed = false;
                        _layout_area.reset();
                        _status = "Bundle loaded";
                        _status_error = false;
                    } catch (const std::exception &e) {
                        _status = e.what();
                        _status_error = true;
                    }
                    _window.req_redraw();
                }

                std::optional<std::chrono::milliseconds> delay() const {
                    return _host && !_failed ? _host->next_task_delay() : std::nullopt;
                }

                bool committing() const {
                    return _host && _host->committing();
                }

                void tasks() {
                    if (!_host || _failed)
                        return;
                    const auto before = _host->uitree().revision();
                    guarded([&] {
                        _host->drain_ready_tasks();
                    });
                    if (_host->uitree().revision() != before)
                        _window.req_redraw();
                }

                void draw(gfx::painter &target, elt::rect px) {
                    const auto scale = _window.scale();
                    _full = {0, 0, static_cast<int>(px.width() / scale), static_cast<int>(px.height() / scale)};
                    geometry();
                    layout();

                    gfx::scaled_painter p(target, scale);
                    p.fill(_full, chrome);
                    if (!_preview.empty()) {
                        const gfx::clip_guard clip(p, _preview);
                        p.fill(_preview, paper);
                        if (_host && !committing()) {
                            _host->controls().paint(p);
                            if (_open)
                                draw_overlay(p);
                        } else {
                            caption(p, inset(_preview, 18, 12),
                                    _host ? "React commit incomplete. Press F5 to reload."
                                          : "Open a trusted React bundle: eltviewer app.js",
                                    chrome);
                        }
                    }
                    if (_open) {
                        draw_elements(p);
                        draw_status(p);
                    }
                }

                void key(const ev::key &event) {
                    const auto &input = event._input;
                    if (input._code == key_code::c && input._mods._ctrl && input._mods._shift) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            cancel();
                            if (!_open)
                                toggle_elements();
                            _pick = !_pick;
                            _hover.reset();
                            _edit.reset();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (input._code == key_code::f12 || input._code == key_code::f5) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            cancel();
                            if (input._code == key_code::f12)
                                toggle_elements();
                            else {
                                _edit.reset();
                                load();
                            }
                        }
                        return;
                    }
                    if (_edit) {
                        if (input._phase == core::input::key_phase::down)
                            edit_key(input);
                        return;
                    }
                    if (_pick && input._code == key_code::escape) {
                        _pick = false;
                        _hover.reset();
                        _window.req_redraw();
                        return;
                    }
                    if (_open && _tree_focus && tree_key(input))
                        return;
                    if (_host && !_failed)
                        guarded([&] {
                            apply(_host->controls().key(input));
                        });
                }

                void pointer(const ev::ptr &event) {
                    if (event._phase == ev::ptr_phase::cancel) {
                        cancel();
                        return;
                    }
                    if (event._btn != ev::btn::left && event._btn != ev::btn::none)
                        return;
                    const auto pos = logical_pos(event._pos);
                    layout();
                    if (_split_drag) {
                        if (event._phase == ev::ptr_phase::up)
                            _split_drag = false;
                        if (event._phase != ev::ptr_phase::down) {
                            _preferred_panel = std::clamp(_full._right - pos._x, 300, 660);
                            geometry();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (event._phase == ev::ptr_phase::down) {
                        if (splitter().contains(pos)) {
                            _split_drag = true;
                            _edit.reset();
                            return;
                        }
                        if (toolbar_hit(pos) || (_open && (_panel.contains(pos) || _pick)))
                            _panel_press = pos;
                        else {
                            _panel_press.reset();
                            _edit.reset();
                            _tree_focus = false;
                        }
                        _preview_press = !_panel_press && _preview.contains(pos);
                    }
                    if (event._phase == ev::ptr_phase::move && !_preview_press)
                        update_hover(pos);
                    if (_panel_press) {
                        if (event._phase == ev::ptr_phase::up) {
                            const auto start = std::exchange(_panel_press, std::nullopt);
                            if (std::abs(pos._x - start->_x) < 10 && std::abs(pos._y - start->_y) < 10)
                                activate(*start, pos);
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (!_host || !_preview_press || _failed)
                        return;
                    using core::ptr_phase;
                    const auto phase = event._phase == ev::ptr_phase::down ? ptr_phase::down
                                       : event._phase == ev::ptr_phase::up ? ptr_phase::up
                                                                           : ptr_phase::move;
                    if (phase == ptr_phase::up)
                        _preview_press = false;
                    guarded([&] {
                        apply(_host->controls().pointer(phase, pos));
                    });
                }

                void wheel(const ev::wheel &event) {
                    const auto pos = logical_pos(event._pos);
                    if (!_open || !_panel.contains(pos) || pos._y < tree_y || pos._y >= _details_top - crumbs_h)
                        return;
                    _wheel_rows -= event._steps * 3.0f;
                    const int rows = static_cast<int>(_wheel_rows);
                    _wheel_rows -= static_cast<float>(rows);
                    shift(rows);
                    update_hover(pos);
                    _window.req_redraw();
                }

                void focus(bool active) {
                    if (!active) {
                        cancel();
                        _edit.reset();
                        _hover.reset();
                        _window.req_redraw();
                    }
                    if (_host && !committing() && _host->controls().window_focus(active))
                        _window.req_redraw();
                }

            private:
                elt::pt logical_pos(elt::ptf pos) const {
                    const auto scale = _window.scale();
                    const auto axis = [scale](float value) {
                        return gfx::unscale_coord(static_cast<int>(std::lround(value * scale)), scale);
                    };
                    return {axis(pos._x), axis(pos._y)};
                }

                template <typename action_t>
                void guarded(action_t action) {
                    try {
                        action();
                        if (committing())
                            throw std::runtime_error("React callback left a commit open; reload the bundle");
                    } catch (const std::exception &e) {
                        _failed = true;
                        _status = e.what();
                        _status_error = true;
                        _window.req_redraw();
                    }
                }

                void apply(ui::input_result result) {
                    if (result._click)
                        _host->click(*result._click);
                    if (result._change) {
                        _host->controls().dispatch_value(*result._change);
                        _host->drain_ready_tasks();
                    }
                    if (result._handled || result._click || result._change)
                        _window.req_redraw();
                }

                void cancel() {
                    if (_host && !committing() && _preview_press)
                        apply(_host->controls().pointer(core::ptr_phase::cancel));
                    _preview_press = false;
                    _panel_press.reset();
                    _split_drag = false;
                }

                void geometry() {
                    const int width = _open ? std::min(_preferred_panel, _full.width() * 3 / 5) : 0;
                    const int x = _full._right - width;
                    _footer = std::max(bar, _full._bottom - footer_h);
                    _panel = width > 0 ? elt::rect{x, 0, _full._right, _footer} : elt::rect{};
                    _preview = {0, 0, x, _full._bottom};
                    _details_top = std::max(tree_y + row_h + crumbs_h, _footer - 342);
                    shift(0);
                }

                int visible() const {
                    return std::max(0, (std::min(_details_top, _footer) - crumbs_h - tree_y) / row_h);
                }

                void shift(int delta) {
                    _scroll = std::clamp(_scroll + delta, 0, std::max(0, static_cast<int>(_rows.size()) - visible()));
                }

                void rebuild_rows() {
                    _rows.clear();
                    if (!_host || committing())
                        return;
                    const auto &tree = _host->uitree();
                    std::erase_if(_collapsed, [&](node_id id) {
                        return !tree.inspect(id);
                    });
                    std::vector<tree_row> pending{{_host->root(), 0}};
                    while (!pending.empty()) {
                        const auto entry = pending.back();
                        pending.pop_back();
                        if (const auto *state = tree.inspect(entry._id)) {
                            _rows.push_back(entry);
                            if (!_collapsed.contains(entry._id))
                                for (auto it = state->_children.rbegin(); it != state->_children.rend(); ++it)
                                    pending.push_back({*it, entry._depth + 1});
                        }
                    }
                    shift(0);
                }

                void layout() {
                    if (!_host || committing())
                        return;
                    const auto &tree = _host->uitree();
                    const auto rev = tree.revisions()._layout;
                    const auto scale = _window.scale();
                    if (_layout_area == _preview && _scale == scale && _layout_rev == rev)
                        return;
                    const measurer measure(_window);
                    _host->controls().layout(_preview, &measure);
                    _layout_area = _preview;
                    _layout_rev = rev;
                    _scale = scale;
                    if (_selected && !tree.attached(_host->root(), *_selected)) {
                        _selected.reset();
                        _edit.reset();
                    }
                    if (_hover && !tree.attached(_host->root(), *_hover))
                        _hover.reset();
                    rebuild_rows();
                }

                const ui::arranged_ctrl *arranged(node_id id) const {
                    if (!_host)
                        return nullptr;
                    const auto &frame = _host->controls().frame();
                    const auto it = std::find_if(frame.begin(), frame.end(), [id](const auto &e) {
                        return e._id == id;
                    });
                    return it == frame.end() ? nullptr : &*it;
                }

                elt::rect splitter() const {
                    if (_panel.empty())
                        return {};
                    const int x = _panel._left;
                    return {x - 4, bar, x + 4, _footer};
                }

                elt::rect pick_button() const {
                    if (_panel.empty())
                        return {};
                    const int x = _panel._left;
                    return {x + 5, 3, x + 34, bar - 3};
                }

                elt::rect reload_button() const {
                    if (_panel.empty())
                        return {};
                    const int right = _panel._right;
                    return {right - 106, 3, right - 32, bar - 3};
                }

                elt::rect close_button() const {
                    if (_panel.empty())
                        return {};
                    const int right = _panel._right;
                    return {right - 31, 3, right - 4, bar - 3};
                }

                bool toolbar_hit(elt::pt pos) const {
                    return pick_button().contains(pos) || reload_button().contains(pos) || close_button().contains(pos);
                }

                elt::rect tab_box(pane tab) const {
                    const int x = _panel._left + 4, y = _details_top;
                    switch (tab) {
                        case pane::styles:
                            return {x, y, x + 63, y + tabs_h};
                        case pane::computed:
                            return {x + 63, y, x + 148, y + tabs_h};
                        case pane::layout:
                            return {x + 148, y, x + 216, y + tabs_h};
                    }
                    return {};
                }

                elt::rect row_rect(int row) const {
                    const int y = tree_y + (row - _scroll) * row_h;
                    return {_panel._left + 10, y, _panel._right - 10, y + row_h};
                }

                int indent(const tree_row &row) const {
                    return std::min(row._depth, std::max(0, (_panel.width() - 164) / 16)) * 16;
                }

                std::optional<int> row_at(elt::pt pos) const {
                    if (!_panel.contains(pos) || pos._y < tree_y || pos._y >= tree_y + visible() * row_h)
                        return std::nullopt;
                    const int index = _scroll + (pos._y - tree_y) / row_h;
                    if (index >= static_cast<int>(_rows.size()) || !row_rect(index).contains(pos))
                        return std::nullopt;
                    return index;
                }

                int row_of(node_id id) const {
                    const auto it = std::find_if(_rows.begin(), _rows.end(), [id](const auto &row) {
                        return row._id == id;
                    });
                    return it == _rows.end() ? -1 : static_cast<int>(it - _rows.begin());
                }

                std::optional<node_id> preview_hit(elt::pt pos) const {
                    if (!_host || committing() || !_preview.contains(pos))
                        return std::nullopt;
                    const auto &frame = _host->controls().frame();
                    for (auto it = frame.rbegin(); it != frame.rend(); ++it)
                        if (it->_bounds.contains(pos))
                            return it->_id;
                    return std::nullopt;
                }

                void update_hover(elt::pt pos) {
                    std::optional<node_id> next;
                    if (_open && !committing()) {
                        if (const auto row = row_at(pos))
                            next = _rows[*row]._id;
                        else if (_pick)
                            next = preview_hit(pos);
                    }
                    if (std::exchange(_hover, next) != next)
                        _window.req_redraw();
                }

                void select(node_id id, bool reveal = false) {
                    if (!_host || committing())
                        return;
                    _edit.reset();
                    _tree_focus = true;
                    _selected = id;
                    if (reveal) {
                        for (const auto *state = _host->uitree().inspect(id); state && state->_parent;
                             state = _host->uitree().inspect(*state->_parent))
                            _collapsed.erase(*state->_parent);
                        rebuild_rows();
                    }
                    const int index = row_of(id);
                    if (index >= 0 && visible() > 0) {
                        if (index < _scroll)
                            _scroll = index;
                        else if (index >= _scroll + visible())
                            _scroll = index - visible() + 1;
                        shift(0);
                    }
                }

                void toggle_branch(node_id id) {
                    if (!_host || committing())
                        return;
                    const auto *state = _host->uitree().inspect(id);
                    if (!state || state->_children.empty())
                        return;
                    if (!_collapsed.erase(id))
                        _collapsed.insert(id);
                    rebuild_rows();
                    select(id);
                }

                bool tree_key(const core::input::key_event &input) {
                    using enum key_code;
                    switch (input._code) {
                        case page_up:
                        case page_down:
                        case up:
                        case down:
                        case left:
                        case right:
                        case home:
                        case end:
                            break;
                        default:
                            return false;
                    }
                    if (input._phase != core::input::key_phase::down || !_host || committing() || _rows.empty())
                        return true;
                    const int current = _selected ? row_of(*_selected) : -1;
                    const int last = static_cast<int>(_rows.size()) - 1;
                    if (input._code == home || input._code == end)
                        select(_rows[input._code == home ? 0 : last]._id);
                    else if (input._code == page_up || input._code == page_down) {
                        const int step = std::max(1, visible());
                        select(_rows[std::clamp(current + (input._code == page_up ? -step : step), 0, last)]._id);
                    } else if (input._code == up || input._code == down)
                        select(_rows[std::clamp(current + (input._code == up ? -1 : 1), 0, last)]._id);
                    else if (current >= 0) {
                        const auto id = _rows[current]._id;
                        if (const auto *state = _host->uitree().inspect(id)) {
                            if (input._code == left) {
                                if (!state->_children.empty() && !_collapsed.contains(id))
                                    toggle_branch(id);
                                else if (state->_parent)
                                    select(*state->_parent);
                            } else if (_collapsed.contains(id))
                                toggle_branch(id);
                            else if (!state->_children.empty())
                                select(state->_children.front());
                        }
                    }
                    _hover.reset();
                    _window.req_redraw();
                    return true;
                }

                const ui::column *column(node_id id) const {
                    return _host ? dynamic_cast<const ui::column *>(_host->uitree().control(id)) : nullptr;
                }

                int prop_y(int index) const {
                    return _details_top + 71 + index * 27;
                }

                elt::rect value_box(int index) const {
                    const int y = prop_y(index), right = _panel._right - 16;
                    return {right - 102, y + 2, right, y + 24};
                }

                void edit_key(const core::input::key_event &input) {
                    auto &edit = *_edit;
                    using enum key_code;
                    if (input._code == escape)
                        _edit.reset();
                    else if (input._code == enter) {
                        int value{};
                        const auto *end = edit._draft.data() + edit._draft.size();
                        const auto result = std::from_chars(edit._draft.data(), end, value);
                        if (result.ec != std::errc{} || result.ptr != end || value > 32767) {
                            _status = "Enter a number from 0 to 32767 dp";
                            _status_error = true;
                        } else {
                            const auto saved = *std::exchange(_edit, std::nullopt);
                            write_prop(saved._id, saved._field, value);
                        }
                    } else if (input._code == backspace || input._code == del) {
                        if (edit._replace || input._code == del)
                            edit._draft.clear();
                        else if (!edit._draft.empty())
                            edit._draft.pop_back();
                        edit._replace = false;
                    } else if (input._code >= digit_0 && input._code <= digit_9 && !input._mods._ctrl &&
                               !input._mods._alt && !input._mods._super && !input._mods._shift) {
                        if (edit._replace)
                            edit._draft.clear();
                        edit._replace = false;
                        if (edit._draft.size() < 5)
                            edit._draft.push_back(
                                static_cast<char>('0' + static_cast<int>(input._code) - static_cast<int>(digit_0)));
                    }
                    _window.req_redraw();
                }

                void write_prop(node_id id, prop field, int value) {
                    if (!_host || committing() || !column(id))
                        return;
                    guarded([&] {
                        _host->set_live_prop(id, prop_name(field), value);
                        _status = std::string(prop_name(field)) + " = " + std::to_string(value) + " dp";
                        _status_error = false;
                    });
                }

                void toggle_elements() {
                    _open = !_open;
                    _pick = false;
                    _hover.reset();
                    _edit.reset();
                    _tree_focus = false;
                    _layout_area.reset();
                    geometry();
                    _window.req_redraw();
                }

                void activate(elt::pt start, elt::pt pos) {
                    const auto hit = [start, pos](elt::rect box) {
                        return box.contains(start) && box.contains(pos);
                    };
                    if (hit(close_button())) {
                        toggle_elements();
                        return;
                    }
                    if (hit(reload_button())) {
                        _edit.reset();
                        load();
                        return;
                    }
                    if (!_open || !_host || committing())
                        return;
                    if (hit(pick_button())) {
                        _pick = !_pick;
                        _edit.reset();
                        _hover.reset();
                        return;
                    }
                    if (_pick && hit(_preview)) {
                        _pick = false;
                        if (const auto id = preview_hit(pos))
                            select(*id, true);
                        _hover.reset();
                        return;
                    }
                    if (!hit(_panel))
                        return;
                    _edit.reset();
                    _tree_focus = true;
                    for (const auto &crumb : breadcrumbs())
                        if (hit(crumb._box)) {
                            select(crumb._id, true);
                            return;
                        }
                    for (const auto tab : {pane::styles, pane::computed, pane::layout})
                        if (hit(tab_box(tab))) {
                            _pane = tab;
                            return;
                        }
                    if (const auto row = row_at(pos); row && row_at(start) == row) {
                        const auto &item = _rows[*row];
                        const auto id = item._id;
                        const auto *state = _host->uitree().inspect(id);
                        if (state && !state->_children.empty() && pos._x < row_rect(*row)._left + indent(item) + 24)
                            toggle_branch(id);
                        else
                            select(id);
                        return;
                    }
                    if (_pane != pane::styles || !_selected || *_selected == _host->root())
                        return;
                    const auto id = *_selected;
                    if (hit(value_box(0))) {
                        if (const auto *state = _host->uitree().inspect(id))
                            guarded([&] {
                                const bool enabled = !state->_enabled;
                                _host->set_live_prop(id, "enabled", enabled);
                                _status = enabled ? "enabled = true" : "enabled = false";
                                _status_error = false;
                            });
                    } else if (const auto *col = column(id); col && (hit(value_box(1)) || hit(value_box(2)))) {
                        const bool pad = hit(value_box(1));
                        _edit = numeric_edit{id, pad ? prop::padding : prop::gap,
                                             std::to_string(pad ? col->padding() : col->gap())};
                    }
                }

                void draw_toolbar(gfx::painter &p) const {
                    const int x = _panel._left, right = _panel._right;
                    p.fill({x + 1, 0, right, bar}, panel);
                    p.fill({x + 1, bar - 1, right, bar}, line);
                    const auto box = pick_button();
                    const int px = box._left + 6, y = 8;
                    if (_pick)
                        p.fill(box, choice);
                    const auto color = _pick ? accent : muted;
                    p.draw_line({px, y}, {px + 16, y}, color);
                    p.draw_line({px, y}, {px, y + 13}, color);
                    p.draw_line({px + 16, y}, {px + 16, y + 10}, color);
                    p.draw_line({px, y + 13}, {px + 5, y + 13}, color);
                    p.draw_line({px + 7, y + 7}, {px + 7, y + 17}, color);
                    p.draw_line({px + 7, y + 7}, {px + 15, y + 14}, color);
                    p.draw_line({px + 7, y + 17}, {px + 11, y + 13}, color);
                    p.draw_line({px + 11, y + 13}, {px + 15, y + 14}, color);
                    p.fill({x + 40, 7, x + 41, bar - 7}, line);
                    caption(p, {x + 46, 0, x + 126, bar - 2}, "Elements", accent, label, gfx::text_align::center);
                    p.fill({x + 46, bar - 2, x + 126, bar}, accent);
                    caption(p, reload_button(), "Reload", muted, regular, gfx::text_align::center);
                    caption(p, close_button(), "x", muted, regular, gfx::text_align::center);
                }

                void draw_overlay(gfx::painter &p) const {
                    const auto id = _hover ? _hover : _selected;
                    if (!id)
                        return;
                    const auto *entry = arranged(*id);
                    if (!entry)
                        return;
                    const auto r = entry->_bounds;
                    if (r.empty())
                        return;
                    const auto color = _hover && _hover != _selected ? cyan : accent;
                    p.stroke_rect(r, color, 2);
                    if (const auto *col = column(*id)) {
                        const int x = std::min(col->padding(), r.width() / 2);
                        const int y = std::min(col->padding(), r.height() / 2);
                        const auto inner = inset(r, x, y);
                        if (col->padding() && !inner.empty())
                            p.stroke_rect(inner, amber);
                    }
                    const auto *state = _host->uitree().inspect(*id);
                    const std::string text =
                        std::string(state ? kind(state->_kind) : "node") + "   " + dims(r.width(), r.height()) + " dp";
                    const int w = std::min(_preview.width(), _window.measure_text(text, small, _scale)._size._w + 16);
                    const int x = std::clamp(r._left, _preview._left, _preview._right - w);
                    const int y = r._top >= _preview._top + 24 ? r._top - 23 : r._bottom;
                    const elt::rect chip{x, y, x + w, y + 23};
                    p.fill(chip, chrome);
                    caption(p, inset(chip, 8, 0), text, color, small);
                }

                void draw_elements(gfx::painter &p) const {
                    if (_panel.empty())
                        return;
                    const gfx::clip_guard clip(p, _panel);
                    const int x = _panel._left, right = _panel._right;
                    p.fill(_panel, panel);
                    p.fill({x, 0, x + 1, _footer}, line);
                    draw_toolbar(p);
                    if (!_host || committing())
                        caption(p, {x + 16, tree_y + 12, right - 16, tree_y + 47}, "No inspectable tree", muted);
                    else
                        for (int i = _scroll; i < _scroll + visible() && i < static_cast<int>(_rows.size()); ++i)
                            draw_row(p, i);
                    const int count = static_cast<int>(_rows.size());
                    const int rows = visible();
                    if (rows > 0 && count > rows && !committing()) {
                        const int h = rows * row_h;
                        const int thumb_h = std::max(12, static_cast<int>(1LL * h * rows / count));
                        const int y = tree_y + static_cast<int>(1LL * (h - thumb_h) * _scroll / (count - rows));
                        p.fill({right - 6, tree_y, right - 2, tree_y + h}, chrome);
                        p.fill({right - 6, y, right - 2, y + thumb_h}, muted);
                    }
                    draw_breadcrumbs(p);
                    draw_details(p);
                }

                void draw_row(gfx::painter &p, int i) const {
                    const auto &row = _rows[i];
                    const auto *state = _host->uitree().inspect(row._id);
                    if (!state)
                        return;
                    const auto box = row_rect(i);
                    const int x = box._left, y = box._top, right = box._right;
                    if (_selected == row._id || _hover == row._id)
                        p.fill(box, _selected == row._id ? choice : raised);
                    if (_selected == row._id)
                        p.fill({x, y, x + 2, box._bottom}, accent);
                    const int offset = indent(row), start = x + 9 + offset;
                    for (int step = 16; step <= offset; step += 16)
                        p.fill({x + step - 4, y, x + step - 3, box._bottom}, line);
                    if (!state->_children.empty())
                        caption(p, {start - 4, y, start + 13, box._bottom}, _collapsed.contains(row._id) ? ">" : "v",
                                muted, label, gfx::text_align::center);
                    std::string name = "<";
                    name += row._id == _host->root() ? "window" : kind(state->_kind);
                    name += ">";
                    const auto pigment = !state->_enabled                          ? muted
                                         : state->_kind == core::node_kind::column ? lilac
                                                                                   : cyan;
                    const int text_x = start + 15;
                    const int w = _window.measure_text(name, regular, _scale)._size._w;
                    caption(p, {text_x, y, std::min(right, text_x + w + 2), box._bottom}, name, pigment);
                    if (!state->_text.empty())
                        caption(p, {text_x + w + 8, y, right - 70, box._bottom}, state->_text, ink);
                    caption(p, {right - 78, y, right - 9, box._bottom}, node_label(row._id), muted, small,
                            gfx::text_align::right);
                }

                std::string node_label(node_id id) const {
                    return "#" + std::to_string(static_cast<std::uint64_t>(id));
                }

                struct breadcrumb {
                        node_id _id;
                        std::string_view _text;
                        elt::rect _box;
                };

                std::vector<breadcrumb> breadcrumbs() const {
                    std::vector<breadcrumb> result;
                    if (!_host || !_selected || committing())
                        return result;
                    int right = _panel._right - 6;
                    const int top = _details_top - crumbs_h;
                    const auto &tree = _host->uitree();
                    auto id = *_selected;
                    for (const auto *node = tree.inspect(id); node; node = tree.inspect(id)) {
                        const auto name = std::string_view(id == _host->root() ? "window" : kind(node->_kind));
                        const int w = _window.measure_text(name, small, _scale)._size._w + 19;
                        if (right - w < _panel._left + 6)
                            break;
                        result.push_back({id, name, {right - w, top + 2, right, top + crumbs_h - 2}});
                        right -= w + 7;
                        if (!node->_parent)
                            break;
                        id = *node->_parent;
                    }
                    if (!result.empty()) {
                        const int shift = _panel._left + 6 - result.back()._box._left;
                        for (auto &crumb : result) {
                            crumb._box._left += shift;
                            crumb._box._right += shift;
                        }
                    }
                    return result;
                }

                void draw_breadcrumbs(gfx::painter &p) const {
                    const int x = _panel._left, right = _panel._right, y = _details_top - crumbs_h;
                    p.fill({x + 1, y, right, _details_top}, panel);
                    p.fill({x + 1, y, right, y + 1}, line);
                    for (const auto &crumb : breadcrumbs()) {
                        const bool active = crumb._id == _selected;
                        if (active)
                            p.fill(crumb._box, choice);
                        caption(p, crumb._box, crumb._text, active ? cyan : muted, small, gfx::text_align::center);
                    }
                }

                void draw_details(gfx::painter &p) const {
                    if (_details_top >= _footer)
                        return;
                    const int x = _panel._left, right = _panel._right, top = _details_top;
                    p.fill({x + 1, top, right, _footer}, chrome);
                    p.fill({x + 1, top, right, top + tabs_h}, panel);
                    p.fill({x + 1, top, right, top + 1}, line);
                    p.fill({x + 1, top + tabs_h - 1, right, top + tabs_h}, line);
                    for (const auto tab : {pane::styles, pane::computed, pane::layout}) {
                        const auto box = tab_box(tab);
                        const bool active = _pane == tab;
                        caption(p, box, pane_names[static_cast<std::size_t>(tab)], active ? accent : muted, label,
                                gfx::text_align::center);
                        if (active)
                            p.fill({box._left, box._bottom - 2, box._right, box._bottom}, accent);
                    }
                    if (!_host || !_selected || committing()) {
                        caption(p, {x + 13, top + 43, right - 13, top + 69}, "No element selected", muted);
                        return;
                    }
                    const auto id = *_selected;
                    const auto *state = _host->uitree().inspect(id);
                    if (!state)
                        return;
                    const auto *col = column(id);
                    if (_pane == pane::computed) {
                        draw_box(p, id, top + tabs_h + 13, col);
                        return;
                    }
                    if (_pane == pane::layout) {
                        caption(p, {x + 13, top + 45, right - 13, top + 69},
                                col ? "Column  /  Vertical layout" : "Native layout", ink, label);
                        if (col)
                            caption(p, {x + 13, top + 72, right - 13, top + 95},
                                    "Gap: " + std::to_string(col->gap()) + " dp", muted);
                        draw_box(p, id, top + 109, col);
                        return;
                    }
                    const int y = top + 40;
                    caption(p, {x + 13, y, right - 16, y + 26},
                            id == _host->root() ? "window (read-only)" : "element {", muted, label);
                    if (id == _host->root())
                        return;
                    prop_row(p, 0, "enabled:", state->_enabled ? "true" : "false", state->_enabled ? green : muted);
                    int rows = 1;
                    if (col) {
                        number_row(p, 1, prop::padding, col->padding());
                        number_row(p, 2, prop::gap, col->gap());
                        rows = 3;
                    } else if (!state->_text.empty()) {
                        caption(p, {x + 23, prop_y(1), x + 67, prop_y(1) + 27}, "text:", lilac);
                        caption(p, {x + 67, prop_y(1), right - 16, prop_y(1) + 27}, state->_text);
                        rows = 2;
                    }
                    caption(p, {x + 13, prop_y(rows), right - 16, prop_y(rows) + 23}, "}", muted);
                    draw_box(p, id, prop_y(rows) + 32, col);
                }

                void prop_row(gfx::painter &p, int row, std::string_view name, std::string_view value, gfx::color color,
                              bool editing = false) const {
                    const int y = prop_y(row), x = _panel._left + 23;
                    const auto box = value_box(row);
                    caption(p, {x, y, box._left - 8, y + 27}, name, lilac);
                    if (editing)
                        p.fill(box, choice);
                    p.stroke_rect(box, editing ? accent : line);
                    caption(p, inset(box, 4, 0), value, color, regular, gfx::text_align::center);
                }

                void number_row(gfx::painter &p, int index, prop field, int value) const {
                    const bool editing = _edit && _edit->_id == _selected && _edit->_field == field;
                    const auto text =
                        editing ? _edit->_draft + (_edit->_replace ? "" : "|") : std::to_string(value) + " dp";
                    prop_row(p, index, std::string(prop_name(field)) + ":", text, accent, editing);
                }

                void draw_box(gfx::painter &p, node_id id, int top, const ui::column *col) const {
                    const int x = _panel._left + 13, right = _panel._right - 13;
                    caption(p, {x, top, right - 90, top + 22}, "Box model", muted, label);
                    const auto *entry = arranged(id);
                    if (!entry) {
                        caption(p, {x, top + 24, right, top + 51}, "This node has no layout bounds.", muted);
                        return;
                    }
                    const auto r = entry->_bounds;
                    const auto outer = dims(r.width(), r.height()) + " dp";
                    if (right - x < 140 || top + 117 > _footer) {
                        caption(p, {x, top + 23, right, top + 49}, outer, accent);
                        return;
                    }
                    const elt::rect box{x, top + 23, right, top + 88};
                    if (!col) {
                        p.fill(box, {147, 189, 231});
                        caption(p, box, outer, chrome, regular, gfx::text_align::center);
                        const auto position = "X " + std::to_string(r._left - _preview._left) + "   Y " +
                                              std::to_string(r._top - _preview._top);
                        caption(p, {x, top + 88, right, top + 113}, position, muted, small, gfx::text_align::right);
                        return;
                    }
                    p.fill(box, {159, 186, 130});
                    p.stroke_rect(box, {110, 137, 90});
                    const int px = std::min(col->padding(), r.width() / 2);
                    const int py = std::min(col->padding(), r.height() / 2);
                    const auto inner = inset(box, 61, 17);
                    p.fill(inner, {147, 189, 231});
                    p.stroke_rect(inner, {88, 132, 174});
                    caption(p, {x + 2, box._top, inner._left, box._bottom}, std::to_string(px), chrome, small,
                            gfx::text_align::center);
                    caption(p, {inner._right, box._top, right - 2, box._bottom}, std::to_string(px), chrome, small,
                            gfx::text_align::center);
                    for (const int y : {box._top, inner._bottom})
                        caption(p, {inner._left, y, inner._right, y + 17}, std::to_string(py), chrome, small,
                                gfx::text_align::center);
                    caption(p, inner, dims(r.width() - px * 2, r.height() - py * 2) + " dp", chrome, regular,
                            gfx::text_align::center);
                    const auto position = "X " + std::to_string(r._left - _preview._left) + "   Y " +
                                          std::to_string(r._top - _preview._top);
                    caption(p, {x, top + 88, right - 110, top + 113}, "Outer " + outer, muted, small);
                    caption(p, {right - 110, top + 88, right, top + 113}, position, muted, small,
                            gfx::text_align::right);
                }

                void draw_status(gfx::painter &p) const {
                    const int x = _panel._left;
                    p.fill({x, _footer, _full._right, _full._bottom}, panel);
                    p.fill({x, _footer, _full._right, _footer + 1}, line);
                    const auto pigment = _status_error ? error : _host ? green : muted;
                    p.fill({x + 10, _footer + 10, x + 15, _footer + 15}, pigment);
                    const auto hint = _edit   ? "Enter Apply   Esc Cancel"
                                      : _pick ? "Click a control   Esc Cancel"
                                              : "F12 Elements";
                    const auto status =
                        _status.empty() ? std::string_view{"Waiting for React bundle"} : std::string_view{_status};
                    caption(p, {x + 22, _footer, _full._right - 152, _full._bottom}, status, pigment, small);
                    caption(p, {_full._right - 180, _footer, _full._right - 14, _full._bottom}, hint, muted, small,
                            gfx::text_align::right);
                }

                wnd &_window;
                std::filesystem::path _bundle;
                std::unique_ptr<runtime::react_host> _host;
                std::string _status;
                std::vector<tree_row> _rows;
                std::optional<node_id> _selected;
                std::optional<elt::rect> _layout_area;
                elt::rect _full{}, _preview{}, _panel{};
                std::unordered_set<node_id> _collapsed;
                std::optional<node_id> _hover;
                std::optional<numeric_edit> _edit;
                float _scale{}, _wheel_rows{};
                std::uint64_t _layout_rev{};
                int _scroll{}, _details_top{}, _footer{}, _preferred_panel{438};
                pane _pane{pane::styles};
                std::optional<elt::pt> _panel_press;
                bool _open{true}, _pick{}, _preview_press{}, _failed{}, _status_error{}, _tree_focus{}, _split_drag{};
        };
    }  // namespace

    int run(const std::filesystem::path &bundle) {
        wnd window(ui::wnd_decor::system, {}, {1240, 776});
        window.set_title("Elate Viewer");
        inspector viewer(window, bundle);
        auto pointer = window.on<ev::ptr>([&](const auto &e) {
            viewer.pointer(e);
        });
        auto wheel = window.on<ev::wheel>([&](const auto &e) {
            viewer.wheel(e);
        });
        auto key = window.on<ev::key>([&](const auto &e) {
            viewer.key(e);
        });
        auto focus = window.on<ev::focus>([&](const auto &e) {
            viewer.focus(e._focused);
        });
        window.show();
        return runtime::run_desktop(window, {[&] {
                                                 return viewer.delay();
                                             },
                                             [&] {
                                                 viewer.tasks();
                                             },
                                             [&](auto &p, auto area) {
                                                 viewer.draw(p, area);
                                             }});
    }
}  // namespace elt::viewer
