#include <algorithm>
#include <elt/ui/ctrl_scene.hpp>
#include <utility>

namespace elt::ui {
    namespace {
        using core::node_id;
        using core::node_state;

        class child_pass final : public layout::children {
            public:
                child_pass(const core::uitree &tree, const node_state &state, std::vector<arranged_ctrl> &frame,
                           layout::measure_ctx ctx, elt::rect parent = {}, bool enabled = true)
                    : _uitree(tree), _state(state), _frame(frame), _ctx(ctx), _parent(parent), _enabled(enabled) {}

                std::size_t count() const noexcept override {
                    return _state._children.size();
                }

                elt::sz measure(std::size_t index, layout::constraints room) override {
                    const auto id = _state._children.at(index);
                    const auto *state = _uitree.inspect(id);
                    const auto *object = _uitree.control(id);
                    if (!state || !object || room._max_w <= 0 || room._max_h <= 0)
                        return {};
                    child_pass pass(_uitree, *state, _frame, _ctx);
                    return room.fit(object->measure({state->_text, state->_enabled}, room, _ctx, pass));
                }

                void arrange(std::size_t index, elt::rect bounds) override {
                    place(_uitree, _state._children.at(index), _frame, _ctx, bounds.intersect(_parent), _enabled);
                }

                static void place(const core::uitree &tree, node_id id, std::vector<arranged_ctrl> &frame,
                                  layout::measure_ctx ctx, elt::rect bounds, bool enabled) {
                    const auto *state = tree.inspect(id);
                    const auto *object = tree.control(id);
                    if (!state || !object || bounds.empty())
                        return;
                    enabled = enabled && state->_enabled;
                    frame.push_back({id, bounds, enabled});
                    child_pass pass(tree, *state, frame, ctx, bounds, enabled);
                    object->arrange(bounds, pass);
                }

            private:
                const core::uitree &_uitree;
                const node_state &_state;
                std::vector<arranged_ctrl> &_frame;
                layout::measure_ctx _ctx;
                elt::rect _parent;
                bool _enabled;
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
            auto *object = _uitree.control(*_pressed);
            if (it == _frame.end() || !object) {
                if (object)
                    object->on_pointer(core::ptr_phase::cancel, false);
                _pressed.reset();
            } else {
                object->on_pointer(core::ptr_phase::move, hit(_ptr_pos) == _pressed);
            }
        }
    }

    void ctrl_scene::paint(gfx::painter &painter) const {
        for (const auto &entry : _frame) {
            const auto *state = _uitree.inspect(entry._id);
            if (const auto *object = _uitree.control(entry._id); state && object)
                object->on_paint(painter, {state->_text, entry._enabled, _window_focused && _focused == entry._id},
                                 entry._bounds);
        }
    }

    std::optional<node_id> ctrl_scene::hit(elt::pt pos) const {
        for (auto it = _frame.rbegin(); it != _frame.rend(); ++it) {
            if (!it->_enabled || !it->_bounds.contains(pos))
                continue;
            if (const auto *object = _uitree.control(it->_id); object && object->accepts_pointer())
                if (_uitree.accepts_input(_root, it->_id))
                    return it->_id;
        }
        return std::nullopt;
    }

    pointer_result ctrl_scene::pointer(core::ptr_phase phase, elt::pt pos) {
        using core::ptr_phase;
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
        const auto object = _uitree.weak_control(id).lock();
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
        const auto result = object->on_pointer_input(phase, inside, pos, bounds);
        return {true, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value}} : std::nullopt};
    }

    bool ctrl_scene::eligible(node_id id) const {
        const auto *object = _uitree.control(id);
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
        if (old)
            if (const auto object = _uitree.weak_control(*old).lock())
                object->on_focus(false);
        if (id)
            if (const auto object = _uitree.weak_control(*id).lock())
                object->on_focus(true);
    }

    std::optional<node_id> ctrl_scene::focused() const {
        return _window_focused && _focused && eligible(*_focused) ? _focused : std::nullopt;
    }

    bool ctrl_scene::window_focus(bool active) {
        if (_window_focused == active)
            return false;
        _window_focused = active;
        if (_focused) {
            if (auto *object = _uitree.control(*_focused); object && (!active || eligible(*_focused)))
                object->on_focus(active);
            if (active && !eligible(*_focused))
                _focused.reset();
        }
        const bool cancelled = !active && pointer(core::ptr_phase::cancel)._handled;
        return cancelled || _focused.has_value();
    }

    void ctrl_scene::advance_focus(bool reverse) {
        std::optional<node_id> first;
        bool found = false;
        const auto candidate = [&](const arranged_ctrl &entry) {
            const auto *object = _uitree.control(entry._id);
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
        if (event._code == key_code::tab && !event._mods._ctrl && !event._mods._alt && !event._mods._super) {
            if (event._phase == key_phase::down)
                advance_focus(event._mods._shift);
            return {true, std::nullopt};
        }
        if (!_focused)
            return {};
        const auto id = *_focused;
        const auto object = _uitree.weak_control(id).lock();
        if (!object)
            return {};
        const auto result = object->on_key(event);
        return {result._handled, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value}} : std::nullopt};
    }

}  // namespace elt::ui
