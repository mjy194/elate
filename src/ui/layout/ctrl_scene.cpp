#include <algorithm>
#include <elt/ui/ctrl_scene.hpp>
#include <utility>

#include "../style/paint_style.hpp"

namespace elt::ui {
    namespace {
        using core::node_id;
        using core::node_state;

        class child_pass final : public layout::children {
            public:
                child_pass(const core::uitree &tree, const node_state &state, std::vector<arranged_ctrl> &frame,
                           layout::measure_ctx ctx, elt::rect parent = {}, bool enabled = true, bool bounded = false)
                    : _uitree(tree),
                      _frame(frame),
                      _ctx(ctx),
                      _parent(parent),
                      _enabled(enabled),
                      _bounded(bounded) {
                    _visual.reserve(state._children.size());
                    for (const auto id : state._children)
                        if (as_ui_ctrl(_uitree.control(id)))
                            _visual.push_back(id);
                }

                std::size_t count() const noexcept override {
                    return _visual.size();
                }

                elt::sz measure(std::size_t index, layout::constraints room) override {
                    const auto id = _visual.at(index);
                    const auto *state = _uitree.inspect(id);
                    const auto *object = as_ui_ctrl(_uitree.control(id));
                    if (!state || !object || room._max_w <= 0 || room._max_h <= 0)
                        return {};
                    const auto &style = object->style();
                    const auto margin = style._margin;
                    const auto border_room = layout::inset_box({0, 0, room._max_w, room._max_h}, margin);
                    const int used_mw = room._max_w - border_room.width(), used_mh = room._max_h - border_room.height();
                    const auto w = style._width < 0 ? border_room.width() : std::min(style._width, border_room.width());
                    const auto h =
                        style._height < 0 ? border_room.height() : std::min(style._height, border_room.height());
                    const auto padding_box = layout::inset_box({0, 0, w, h}, style.layout_border());
                    // Legacy custom controls receive their original measurement room and account
                    // for padding() themselves. Only an authored style is measured by the scene.
                    const auto body = style._padding ? layout::inset_box(padding_box, *style._padding) : padding_box;
                    const layout::constraints inner_room{body.width(), body.height()};
                    child_pass pass(_uitree, *state, _frame, _ctx);
                    auto result =
                        inner_room.fit(object->measure({state->_text, state->_enabled}, inner_room, _ctx, pass));
                    result._w = (style._width < 0 ? result._w + (w - body.width()) : w) + used_mw;
                    result._h = (style._height < 0 ? result._h + (h - body.height()) : h) + used_mh;
                    return result;
                }

                layout::child_size size_hint(std::size_t index) const override {
                    if (const auto *object = as_ui_ctrl(_uitree.control(_visual.at(index))))
                        return {outer_width(object->style()), object->style()._grow};
                    return {};
                }

                void arrange(std::size_t index, elt::rect bounds) override {
                    const auto id = _visual.at(index);
                    bounds = bounds.intersect(_parent);
                    place(_uitree, id, _frame, _ctx, bounds, _enabled, _bounded);
                }

                static void place(const core::uitree &tree, node_id id, std::vector<arranged_ctrl> &frame,
                                  layout::measure_ctx ctx, elt::rect bounds, bool enabled, bool bounded = false) {
                    const auto *state = tree.inspect(id);
                    const auto *object = as_ui_ctrl(tree.control(id));
                    if (!state || !object || bounds.empty())
                        return;
                    enabled = enabled && state->_enabled;
                    const auto &style = object->style();
                    // A parent may offer a whole track; unoccupied track slack is not margin.
                    const auto outer = limit_size(bounds, style);
                    bounds = layout::inset_box(outer, style._margin);
                    if (bounds.empty())
                        return;
                    const auto border = style.layout_border();
                    const auto padding_box = layout::inset_box(bounds, border);
                    const auto edges = style._padding ? *style._padding : insets::uniform(object->padding());
                    const auto content = layout::inset_box(padding_box, edges);
                    bounded = bounded || border > 0 || (style._padding && edges != insets{});
                    frame.push_back({id, bounds, enabled, padding_box, content, bounded, outer});
                    if (!content.empty()) {
                        child_pass pass(tree, *state, frame, ctx, content, enabled, bounded);
                        object->arrange(style._padding ? content : padding_box, pass);
                    }
                }

            private:
                static int outer_extent(int value, int first, int last) {
                    if (value < 0)
                        return -1;
                    return static_cast<int>(std::clamp<std::int64_t>(
                        static_cast<std::int64_t>(value) + std::max(0, first) + std::max(0, last), 0,
                        std::numeric_limits<int>::max()));
                }

                static int outer_width(const ctrl_style &style) {
                    return outer_extent(style._width, style._margin._left, style._margin._right);
                }

                static rect limit_size(rect bounds, const ctrl_style &style) {
                    const int w = outer_width(style),
                              h = outer_extent(style._height, style._margin._top, style._margin._bottom);
                    if (w >= 0)
                        bounds._right = bounds._left + std::min(bounds.width(), w);
                    if (h >= 0)
                        bounds._bottom = bounds._top + std::min(bounds.height(), h);
                    return bounds;
                }

                const core::uitree &_uitree;
                std::vector<node_id> _visual;
                std::vector<arranged_ctrl> &_frame;
                layout::measure_ctx _ctx;
                elt::rect _parent;
                bool _enabled, _bounded;
        };

    }  // namespace

    void ctrl_scene::layout(elt::rect viewport, const gfx::text_measurer *measurer) {
        std::vector<arranged_ctrl> next;
        next.reserve(_frame.size());
        child_pass::place(_uitree, _root, next, {measurer}, viewport, true);
        _frame.swap(next);
        if (_focused && !eligible(*_focused))
            set_focus(std::nullopt);
        if (_pressed) {
            const auto it = std::find_if(_frame.begin(), _frame.end(), [&](const arranged_ctrl &entry) {
                return entry._id == *_pressed && entry._enabled;
            });
            auto *object = as_ui_ctrl(_uitree.control(*_pressed));
            if (it == _frame.end() || !object) {
                if (object)
                    object->on_pointer(ptr_phase::cancel, false);
                _pressed.reset();
            } else {
                object->on_pointer(ptr_phase::move, hit(_ptr_pos) == _pressed);
            }
        }
    }

    void ctrl_scene::paint(gfx::painter &painter) const {
        for (const auto &entry : _frame) {
            const auto *state = _uitree.inspect(entry._id);
            if (const auto *object = as_ui_ctrl(_uitree.control(entry._id)); state && object) {
                auto style = object->style();
                const bool focused = _window_focused && _focused == entry._id;
                if (style._hover_border && entry._enabled &&
                    (focused || (_hover_pos && entry._bounds.contains(*_hover_pos))))
                    style._border = *style._hover_border;
                const ctrl_props props{state->_text, entry._enabled, focused};
                if (!style._background)
                    style._background = object->default_background(props);
                paint_style(painter, entry._bounds, style);
                if (entry._bounded_paint) {
                    // An authored inset changes a control's own paint box. A legacy native control
                    // still receives the padding box and may use padding() in its own paint method.
                    const auto paint_box = style._padding ? entry._content_box : entry._padding_box;
                    if (!paint_box.empty()) {
                        const gfx::clip_guard clip(painter, paint_box);
                        object->on_paint(painter, props, paint_box);
                    }
                } else
                    object->on_paint(painter, props, entry._bounds);
            }
        }
    }

    std::optional<node_id> ctrl_scene::hit(elt::pt pos) const {
        for (auto it = _frame.rbegin(); it != _frame.rend(); ++it) {
            if (!it->_enabled || !it->_bounds.contains(pos))
                continue;
            if (const auto *object = as_ui_ctrl(_uitree.control(it->_id)); object && object->accepts_pointer())
                if (_uitree.accepts_input(_root, it->_id))
                    return it->_id;
        }
        return std::nullopt;
    }

    bool ctrl_scene::hover(std::optional<elt::pt> pos) {
        if (pos == _hover_pos)
            return false;
        const auto previous = std::exchange(_hover_pos, pos);
        return std::any_of(_frame.begin(), _frame.end(), [&](const arranged_ctrl &entry) {
            const bool was_hovered = previous && entry._bounds.contains(*previous);
            const bool is_hovered = pos && entry._bounds.contains(*pos);
            if (was_hovered == is_hovered || !entry._enabled || (_window_focused && _focused == entry._id))
                return false;
            const auto *object = as_ui_ctrl(_uitree.control(entry._id));
            return object && object->style()._border_width > 0 && object->style()._hover_border &&
                   object->style()._hover_border != object->style()._border;
        });
    }

    pointer_result ctrl_scene::pointer(ptr_phase phase, elt::pt pos) {
        _ptr_pos = pos;
        if (phase == ptr_phase::down) {
            if (_pressed)
                pointer(ptr_phase::cancel);
            _ptr_pos = pos;
            _pressed = hit(pos);
            if (_pressed && eligible(*_pressed))
                set_focus(_pressed);
        }
        if (!_pressed)
            return {};
        const auto id = *_pressed;
        const bool inside = phase != ptr_phase::cancel && hit(pos) == id;
        if (phase == ptr_phase::up || phase == ptr_phase::cancel)
            _pressed.reset();
        const auto holder = _uitree.weak_control(id).lock();
        auto *object = as_ui_ctrl(holder.get());
        if (!object) {
            _pressed.reset();
            return {};
        }
        const auto occupied = std::find_if(_frame.begin(), _frame.end(), [id](const auto &item) {
            return item._id == id && item._enabled;
        });
        const auto bounds = occupied == _frame.end() ? elt::rect{} : occupied->_bounds;
        if (phase != ptr_phase::cancel && (!_uitree.accepts_input(_root, id) || bounds.empty())) {
            _pressed.reset();
            object->on_pointer(ptr_phase::cancel, false);
            return {};
        }
        const auto input_box = occupied == _frame.end()   ? elt::rect{}
                               : object->style()._padding ? occupied->_content_box
                                                          : occupied->_padding_box;
        const auto result = object->on_pointer_input(phase, inside, pos, input_box);
        return {true, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value, result._y}}
                              : std::nullopt};
    }

    bool ctrl_scene::eligible(node_id id) const {
        const auto *object = as_ui_ctrl(_uitree.control(id));
        return object && object->focusable() && _uitree.accepts_input(_root, id) &&
               std::any_of(_frame.begin(), _frame.end(), [id](const arranged_ctrl &entry) {
                   return entry._id == id && entry._enabled;
               });
    }

    void ctrl_scene::set_focus(std::optional<node_id> id) {
        if (_focused == id)
            return;
        const auto old = std::exchange(_focused, id);
        if (!_window_focused)
            return;
        if (old) {
            const auto holder = _uitree.weak_control(*old).lock();
            if (auto *object = as_ui_ctrl(holder.get()))
                object->on_focus(false);
        }
        if (id) {
            const auto holder = _uitree.weak_control(*id).lock();
            if (auto *object = as_ui_ctrl(holder.get()))
                object->on_focus(true);
        }
    }

    std::optional<node_id> ctrl_scene::focused() const {
        return _window_focused && _focused && eligible(*_focused) ? _focused : std::nullopt;
    }

    bool ctrl_scene::window_focus(bool active) {
        if (_window_focused == active)
            return false;
        _window_focused = active;
        if (_focused) {
            if (auto *object = as_ui_ctrl(_uitree.control(*_focused)); object && (!active || eligible(*_focused)))
                object->on_focus(active);
            if (active && !eligible(*_focused))
                _focused.reset();
        }
        const bool cancelled = !active && pointer(ptr_phase::cancel)._handled;
        const bool hover_changed = !active && hover(std::nullopt);
        return cancelled || hover_changed || _focused.has_value();
    }

    void ctrl_scene::advance_focus(bool reverse) {
        std::optional<node_id> first;
        bool found = false;
        const auto candidate = [&](const arranged_ctrl &entry) {
            const auto *object = as_ui_ctrl(_uitree.control(entry._id));
            if (!entry._enabled || !object || !object->focusable() || !_uitree.accepts_input(_root, entry._id))
                return false;
            if (!first)
                first = entry._id;
            if (found) {
                set_focus(entry._id);
                return true;
            }
            if (_focused == entry._id)
                found = true;
            return false;
        };
        // Reverse traversal uses the same paint-tree order, not creation-time IDs.
        if (reverse) {
            for (auto it = _frame.rbegin(); it != _frame.rend(); ++it)
                if (candidate(*it))
                    return;
        } else {
            for (const auto &entry : _frame)
                if (candidate(entry))
                    return;
        }
        set_focus(first);
    }

    bool ctrl_scene::dispatch_click(node_id id) {
        if (!_uitree.accepts_input(_root, id))
            return false;
        const auto control = _uitree.weak_control(id).lock();
        return control && control->emit(core::event::ctrl::click{id}) != 0;
    }

    bool ctrl_scene::dispatch_value(core::event::ctrl::value_change change) {
        if (!_uitree.accepts_input(_root, change._source))
            return false;
        const auto control = _uitree.weak_control(change._source).lock();
        return control && control->emit(change) != 0;
    }

    input_result ctrl_scene::key(const core::input::key_event &event) {
        using namespace core::input;
        if (!_window_focused)
            return {};
        if (_focused && !eligible(*_focused))
            set_focus(std::nullopt);
        if (_focused && event._phase == key_phase::down && _key_down) {
            const auto target = *_focused;
            if (_key_down(target, event) || !_focused || *_focused != target || !eligible(target))
                return {true, std::nullopt};
        }
        if (event._code == key_code::tab && !event._mods._ctrl && !event._mods._alt && !event._mods._super) {
            if (event._phase == key_phase::down)
                advance_focus(event._mods._shift);
            return {true, std::nullopt};
        }
        if (!_focused)
            return {};
        const auto id = *_focused;
        const auto holder = _uitree.weak_control(id).lock();
        auto *object = as_ui_ctrl(holder.get());
        if (!object)
            return {};
        const auto result = object->on_key(event);
        return {result._handled, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value, result._y}}
                              : std::nullopt};
    }

}  // namespace elt::ui
