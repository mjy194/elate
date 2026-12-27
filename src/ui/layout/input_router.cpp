#include <algorithm>
#include <elt/ui/input_router.hpp>
#include <utility>

namespace elt::ui {
    using core::node_id;
    namespace input = core::input;

    std::optional<node_id> input_router::hit_target(elt::pt pos) const {
        auto &tree = _scene.uitree();
        for (auto it = _scene.frame().rbegin(); it != _scene.frame().rend(); ++it) {
            if (!it->_enabled || !it->_bounds.contains(pos))
                continue;
            const auto *object = as_ui_ctrl(tree.control(it->_id));
            if (object && object->accepts_pointer() && tree.accepts_input(_scene.root(), it->_id))
                return it->_id;
        }
        return std::nullopt;
    }

    bool input_router::eligible(node_id id) const {
        auto &tree = _scene.uitree();
        const auto *object = as_ui_ctrl(tree.control(id));
        return object && object->focusable() && tree.accepts_input(_scene.root(), id) &&
               std::any_of(_scene.frame().begin(), _scene.frame().end(), [id](const arranged_ctrl &entry) {
                   return entry._id == id && entry._enabled;
               });
    }

    void input_router::set_focus(std::optional<node_id> id) {
        if (_focused == id)
            return;
        auto &tree = _scene.uitree();
        const auto old = std::exchange(_focused, id);
        if (!_window_focused)
            return;
        if (old) {
            const auto holder = tree.weak_control(*old).lock();
            if (auto *object = as_ui_ctrl(holder.get()))
                object->on_focus(false);
        }
        if (id && _focused == id && _window_focused) {
            const auto holder = tree.weak_control(*id).lock();
            if (auto *object = as_ui_ctrl(holder.get()))
                object->on_focus(true);
        }
    }

    bool input_router::reconcile() {
        bool changed = false;
        if (_focused && !eligible(*_focused)) {
            set_focus(std::nullopt);
            changed = true;
        }
        if (!_pressed)
            return changed;
        const auto id = *_pressed;
        const auto frame = std::find_if(_scene.frame().begin(), _scene.frame().end(), [id](const auto &entry) {
            return entry._id == id && entry._enabled;
        });
        auto &tree = _scene.uitree();
        const auto holder = tree.weak_control(id).lock();
        auto *object = as_ui_ctrl(holder.get());
        if (frame == _scene.frame().end() || !object || !tree.accepts_input(_scene.root(), id)) {
            _pressed.reset();
            if (object)
                object->on_pointer(ptr_phase::cancel, false);
            changed = true;
        } else
            object->on_pointer(ptr_phase::move, hit_target(_ptr_pos) == _pressed);
        return changed;
    }

    bool input_router::hover(std::optional<elt::pt> pos) {
        if (pos == _hover_pos)
            return false;
        const auto previous = std::exchange(_hover_pos, pos);
        for (const auto &entry : _scene.frame()) {
            const bool was_hovered = previous && entry._bounds.contains(*previous);
            const bool is_hovered = pos && entry._bounds.contains(*pos);
            if (was_hovered == is_hovered || !entry._enabled || (_window_focused && _focused == entry._id))
                continue;
            const auto *object = as_ui_ctrl(_scene.uitree().control(entry._id));
            if (object && object->style()._border_width > 0 && object->style()._hover_border &&
                object->style()._hover_border != object->style()._border)
                return true;
        }
        return false;
    }

    input_result input_router::pointer(ptr_phase phase, elt::pt pos) {
        _ptr_pos = pos;
        if (phase == ptr_phase::down) {
            if (_pressed)
                pointer(ptr_phase::cancel, pos);
            _pressed = hit_target(pos);
            if (_pressed && eligible(*_pressed))
                set_focus(_pressed);
        }
        if (!_pressed)
            return {};
        const auto id = *_pressed;
        const bool inside = phase != ptr_phase::cancel && hit_target(pos) == id;
        if (phase == ptr_phase::up || phase == ptr_phase::cancel)
            _pressed.reset();
        auto &tree = _scene.uitree();
        const auto holder = tree.weak_control(id).lock();
        auto *object = as_ui_ctrl(holder.get());
        if (!object) {
            _pressed.reset();
            return {};
        }
        const auto occupied = std::find_if(_scene.frame().begin(), _scene.frame().end(), [id](const auto &item) {
            return item._id == id && item._enabled;
        });
        const auto bounds = occupied == _scene.frame().end() ? elt::rect{} : occupied->_bounds;
        if (phase != ptr_phase::cancel && (!tree.accepts_input(_scene.root(), id) || bounds.empty())) {
            _pressed.reset();
            object->on_pointer(ptr_phase::cancel, false);
            return {};
        }
        const auto input_box = occupied == _scene.frame().end() ? elt::rect{}
                               : object->style()._padding       ? occupied->_content_box
                                                                : occupied->_padding_box;
        const auto result = object->on_pointer_input(phase, inside, pos, input_box);
        return {true, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value, result._y}}
                              : std::nullopt};
    }

    void input_router::advance_focus(bool reverse) {
        std::optional<node_id> first;
        bool found = false;
        const auto candidate = [&](const arranged_ctrl &entry) {
            const auto *object = as_ui_ctrl(_scene.uitree().control(entry._id));
            if (!entry._enabled || !object || !object->focusable() ||
                !_scene.uitree().accepts_input(_scene.root(), entry._id))
                return false;
            if (!first)
                first = entry._id;
            if (found) {
                set_focus(entry._id);
                return true;
            }
            found |= _focused == entry._id;
            return false;
        };
        if (reverse) {
            for (auto it = _scene.frame().rbegin(); it != _scene.frame().rend(); ++it)
                if (candidate(*it))
                    return;
        } else
            for (const auto &entry : _scene.frame())
                if (candidate(entry))
                    return;
        set_focus(first);
    }

    input_result input_router::key(const input::key_event &event) {
        if (_focused && !eligible(*_focused))
            set_focus(std::nullopt);
        if (!_window_focused)
            return {};
        if (_focused && event._phase == input::key_phase::down && _key_down) {
            const auto target = *_focused;
            if (_key_down(target, event) || !_focused || *_focused != target || !eligible(target))
                return {true};
        }
        if (event._code == input::key_code::tab && !event._mods._ctrl && !event._mods._alt && !event._mods._super) {
            if (event._phase == input::key_phase::down)
                advance_focus(event._mods._shift);
            return {true};
        }
        if (!_focused)
            return {};
        const auto id = *_focused;
        const auto holder = _scene.uitree().weak_control(id).lock();
        auto *object = as_ui_ctrl(holder.get());
        if (!object)
            return {};
        const auto result = object->on_key(event);
        return {result._handled, result._click ? std::optional{id} : std::nullopt,
                result._value ? std::optional{core::event::ctrl::value_change{id, *result._value, result._y}}
                              : std::nullopt};
    }

    bool input_router::focus(bool active) {
        if (_window_focused == active)
            return false;
        _window_focused = active;
        if (active && _focused && !eligible(*_focused))
            _focused.reset();
        if (_focused) {
            const auto holder = _scene.uitree().weak_control(*_focused).lock();
            if (auto *object = as_ui_ctrl(holder.get()))
                object->on_focus(active);
        }
        const bool cancelled = !active && pointer(ptr_phase::cancel)._handled;
        const bool hover_changed = !active && hover(std::nullopt);
        return cancelled || hover_changed || _focused.has_value();
    }

    std::optional<node_id> input_router::focused() const {
        return _window_focused && _focused && eligible(*_focused) ? _focused : std::nullopt;
    }

    bool input_router::dispatch_click(node_id id) {
        const auto &tree = _scene.uitree();
        const auto holder = tree.weak_control(id).lock();
        return holder && tree.accepts_input(_scene.root(), id) && holder->emit(core::event::ctrl::click{id}) != 0;
    }

    bool input_router::dispatch_value(const core::event::ctrl::value_change &change) {
        const auto &tree = _scene.uitree();
        const auto holder = tree.weak_control(change._source).lock();
        return holder && tree.accepts_input(_scene.root(), change._source) && holder->emit(change) != 0;
    }

    bool input_router::dispatch(const input_result &result) {
        if (result._click)
            dispatch_click(*result._click);
        if (result._change)
            dispatch_value(*result._change);
        return result._handled || result._click.has_value() || result._change.has_value();
    }
}  // namespace elt::ui
