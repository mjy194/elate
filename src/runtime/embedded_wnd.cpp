#include <algorithm>
#include <stdexcept>
#include <utility>

#include "wnd_impl.hpp"

namespace elt::ui {
    namespace ev = event::wnd;

    namespace {
        void validate_bounds(rect bounds) {
            const auto width = static_cast<long long>(bounds._right) - bounds._left;
            const auto height = static_cast<long long>(bounds._bottom) - bounds._top;
            if (width < 1 || height < 1 || width > 16383 || height > 16383)
                throw std::invalid_argument("embedded window size must be 1–16383 logical units");
        }
    }  // namespace

    wnd::wnd(wnd &parent, rect bounds, runtime::wnd_tasks tasks, wnd_hooks hooks)
        : _impl(std::make_unique<impl>(*parent._impl, bounds, std::move(tasks), std::move(hooks))) {}

    wnd::impl::impl(impl &parent, rect bounds, runtime::wnd_tasks tasks, wnd_hooks hooks)
        : _hooks(std::move(hooks)), _tasks(std::move(tasks)), _parent(&parent), _bounds(bounds) {
        validate_bounds(bounds);
        if (parent._closed || parent._closing)
            throw std::logic_error("cannot embed in a closed window");
        if (_tasks._events || static_cast<bool>(_tasks._next_task) != static_cast<bool>(_tasks._run_tasks))
            throw std::invalid_argument("embedded windows inherit the queue and require paired task callbacks");
        _device_scale = parent.scale();
        _app = parent._app;
        _app_owner = parent._app_owner;
        parent._children.push_back(reference());
    }

    wnd::impl::~impl() {
        close_children(false);
        if (_parent) {
            release_input(false);
            std::erase_if(_parent->_children, [this](const ref &child) {
                return child._ptr == this;
            });
            if (_shown && !_closed)
                _parent->invalidate();
        }
    }

    void wnd::impl::close_children(bool notify) {
        if (notify) {
            // A closed handler can destroy a sibling. Keep the actual links until teardown,
            // including if a callback throws before the cascade has finished.
            const auto children = _children;
            for (const auto &entry : children) {
                if (auto *child = entry.get(); child && !child->_closing)
                    child->dispatch(ev::closed{});
                // get() filters closed windows, which can still outlive their parent.
                if (!entry._lifetime.expired() && entry._ptr->_parent == this)
                    entry._ptr->_parent = nullptr;
            }
            _children.clear();
            return;
        }
        // Destruction is silent. Even already-closed children can outlive their parent.
        for (const auto &entry : _children) {
            if (entry._lifetime.expired())
                continue;
            auto &child = *entry._ptr;
            child.close_children(false);
            child.release_input(false);
            child._closed = true;
            child._parent = nullptr;
        }
        _children.clear();
    }

    wnd_mode wnd::mode() const noexcept {
        return _impl->_backend ? (_impl->_owned ? wnd_mode::owned : wnd_mode::top_level) : wnd_mode::embedded;
    }

    rect wnd::bounds() const noexcept {
        return _impl->_bounds;
    }

    void wnd::detach(wnd &owner, wnd_decor decor) {
        auto &state = *_impl;
        auto &target = *owner._impl;
        if (state._closed || state._closing || state._backend || !state._parent)
            throw std::logic_error("only a live embedded window can detach");
        if (target._closed || target._closing || target._app.expired() || target._app.lock() != state._app.lock())
            throw std::invalid_argument("owned owner must be live and in the same app");
        for (auto *ancestor = &target; ancestor; ancestor = ancestor->_parent)
            if (ancestor == &state)
                throw std::invalid_argument("cannot detach a window into its own subtree");
        if (std::any_of(state._children.begin(), state._children.end(), [](const impl::ref &entry) {
                auto *child = entry.get();
                return child && child->_backend && child->_owned;
            }))
            throw std::logic_error("cannot detach a window with owned descendants");
        const auto bounds = state._bounds;
        const auto old_device_scale = state._device_scale;
        const auto parent_scale = state._parent->scale();
        auto *old_parent = state._parent;
        state.release_input(true);
        ++state._attachment_generation;
        state._owned = true;
        state._owned_owner = target.reference();
        std::erase_if(old_parent->_children, [&](const impl::ref &entry) {
            return entry._ptr == &state;
        });
        state._parent = &target;
        target._children.push_back(state.reference());
        try {
            state.create_backend(decor, {static_cast<float>(bounds.width()), static_cast<float>(bounds.height())},
                                 target.root()._backend.get());
            state._bounds = {0, 0, bounds.width(), bounds.height()};
            state._presentation->close();
            state._presentation.reset();
            state._presentation = std::make_unique<core::event_scope>();
            if (state._shown)
                state._backend->show();
            state._parent->invalidate();
            state._device_scale = state.scale();
            if (parent_scale != state._device_scale)
                state.dispatch(ev::metrics_changed{});
            if (!state._app.expired() && state._app_owner)
                state._app_owner->promote(*this);
        } catch (...) {
            if (state._backend)
                state._backend->release();
            state._backend.reset();
            if (!state._presentation)
                state._presentation = std::make_unique<core::event_scope>();
            state._bounds = bounds;
            state._device_scale = old_device_scale;
            state._owned = false;
            state._owned_owner = {};
            std::erase_if(target._children, [&](const impl::ref &entry) {
                return entry._ptr == &state;
            });
            state._parent = old_parent;
            old_parent->_children.push_back(state.reference());
            throw;
        }
        old_parent->invalidate();
        state.invalidate();
    }

    void wnd::attach(wnd &parent, rect bounds) {
        auto &state = *_impl;
        auto &target = *parent._impl;
        if (state._closed || state._closing || !state._backend || !state._owned)
            throw std::logic_error("only a live owned window can attach");
        if (target._closed || target._closing || target._app.expired() || target._app.lock() != state._app.lock())
            throw std::invalid_argument("embedded parent must be live and in the same app");
        for (auto *ancestor = &target; ancestor; ancestor = ancestor->_parent)
            if (ancestor == &state)
                throw std::invalid_argument("cannot attach a window into its own subtree");
        validate_bounds(bounds);
        if (std::any_of(state._children.begin(), state._children.end(), [](const impl::ref &entry) {
                auto *child = entry.get();
                return child && child->_backend && child->_owned;
            }))
            throw std::logic_error("cannot attach a window with owned descendants");
        const auto old_parent = state._parent;
        const auto old_bounds = state._bounds;
        const auto old_scale = state.scale();
        state.release_input(true);
        ++state._attachment_generation;
        state._presentation->close();
        state._backend->release();
        state.retire_backend();
        if (!state._app.expired() && state._app_owner)
            state._app_owner->demote(*this);
        if (old_parent)
            std::erase_if(old_parent->_children, [&](const impl::ref &entry) {
                return entry._ptr == &state;
            });
        state._parent = &target;
        state._bounds = bounds;
        state._owned = false;
        state._owned_owner = {};
        state._presentation = std::make_unique<core::event_scope>();
        state._device_scale = target.scale();
        target._children.push_back(state.reference());
        if (old_parent)
            old_parent->invalidate();
        target.invalidate();
        if (old_bounds.width() != bounds.width() || old_bounds.height() != bounds.height() ||
            old_scale != state._device_scale)
            state.dispatch(ev::metrics_changed{});
        state.invalidate();
    }

    void wnd::set_bounds(rect bounds) {
        if (_impl->_backend)
            throw std::logic_error("set_bounds requires an embedded window");
        if (_impl->_closed || _impl->_bounds == bounds)
            return;
        validate_bounds(bounds);
        _impl->clear_hover(true);
        const auto previous = std::exchange(_impl->_bounds, bounds);
        _impl->invalidate();
        if (previous.width() != bounds.width() || previous.height() != bounds.height())
            _impl->dispatch(ev::metrics_changed{});
    }

    wnd::impl &wnd::impl::root() noexcept {
        auto *current = this;
        while (current->_parent && !(current->_backend && current->_owned))
            current = current->_parent;
        return *current;
    }

    float wnd::impl::scale() const {
        return _backend ? _backend->scale() : _device_scale;
    }

    void wnd::impl::update_metrics() {
        const auto dpi = scale();
        const auto children = _children;
        for (const auto &entry : children) {
            if (auto *child = entry.get(); child && !child->_owned && child->_device_scale != dpi) {
                child->_device_scale = dpi;
                child->dispatch(ev::metrics_changed{});
            }
        }
    }

    void wnd::impl::invalidate() {
        _record_pending = true;
        if (_shown && _parent && !(_backend && _owned))
            _parent->invalidate();
    }

    rect wnd::impl::pixels() const {
        const auto dpi = scale();
        return {gfx::scale_coord(_bounds._left, dpi), gfx::scale_coord(_bounds._top, dpi),
                gfx::scale_coord(_bounds._right, dpi), gfx::scale_coord(_bounds._bottom, dpi)};
    }

    void wnd::impl::compose(gfx::painter &target, rect area) {
        if (_children.empty())
            return;
        const auto lifetime = _subscriptions.target();
        const auto children = _children;
        for (const auto &entry : children) {
            if (lifetime.expired() || _closed)
                return;
            auto *child = entry.get();
            if (!child || !child->_shown || (child->_backend && child->_owned))
                continue;
            const auto box = child->pixels();
            const auto visible = box.intersect(area);
            if (visible.empty())
                continue;
            const rect local_area{0, 0, box.width(), box.height()};
            child->record(child->_tasks, local_area);
            if (lifetime.expired() || _closed)
                return;
            if (!entry.get() || child->pixels() != box)
                continue;
            const gfx::clip_guard clip(target, visible);
            gfx::scaled_painter local(target, 1, {box._left, box._top});
            child->replay(local, local_area);
        }
    }

    wnd::impl *wnd::impl::hit(pt pixel) {
        if (_backend && !_children.empty()) {
            const auto size = _backend->client_sz();
            const auto end = gfx::window_to_physical({size._w, size._h}, scale());
            if (!rect{0, 0, end._x, end._y}.contains(pixel))
                return this;
        }
        for (auto it = _children.rbegin(); it != _children.rend(); ++it) {
            auto *child = it->get();
            if (!child || !child->_shown || child->_closing || (child->_backend && child->_owned))
                continue;
            const auto box = child->pixels();
            if (box.contains(pixel))
                return child->hit({pixel._x - box._left, pixel._y - box._top});
        }
        return this;
    }

    ptf wnd::impl::local(ptf pos) const {
        for (auto *current = this; current->_parent; current = current->_parent) {
            if (current->_backend && current->_owned)
                break;
            const auto box = current->pixels();
            pos._x -= box._left / current->scale();
            pos._y -= box._top / current->scale();
        }
        return pos;
    }

    void wnd::impl::clear_hover(bool notify) {
        auto &owner = root();
        auto *hovered = owner._hover.get();
        if (!hovered)
            return;
        bool belongs = false;
        for (auto *current = hovered; current; current = current->_parent) {
            if (current == this) {
                belongs = true;
                break;
            }
        }
        if (!belongs)
            return;
        const auto hover = std::exchange(owner._hover, {});
        hovered = hover.get();
        if (notify && hovered && !hovered->_closed)
            hovered->dispatch(ev::ptr_leave{});
    }

    void wnd::impl::release_input(bool notify) {
        auto &owner = root();
        const auto self_lifetime = _subscriptions.target();
        const auto owner_lifetime = owner._subscriptions.target();
        clear_hover(notify);
        if (self_lifetime.expired() || owner_lifetime.expired())
            return;
        if (owner._capture.get() == this) {
            owner._capture = {};
            if (notify) {
                const auto buttons = std::exchange(owner._buttons, 0u);
                const auto last_pos = owner._last_pos;
                owner._swallow_buttons |= buttons;
                for (auto button : {ev::btn::left, ev::btn::middle, ev::btn::right}) {
                    if (buttons & (1u << static_cast<unsigned>(button))) {
                        dispatch(ev::ptr{ev::ptr_phase::cancel, local(last_pos), button});
                        if (self_lifetime.expired() || owner_lifetime.expired())
                            return;
                    }
                }
            }
            // Keep the button mask until the backend delivers the matching up/cancel.
        }
        if (owner_lifetime.expired())
            return;
        if (owner._focus.get() == this) {
            owner._focus = {};
            if (notify && this != &owner) {
                dispatch(ev::focus{false});
                if (!owner_lifetime.expired() && !owner._closing && !owner._closed)
                    owner.dispatch(ev::focus{true});
            }
        }
    }

    // Only native events enter here. Child dispatch never walks the tree a second time.
    bool wnd::impl::route_input(const wnd_event &event) {
        if (_closed)
            return true;
        if (const auto *p = std::get_if<ev::ptr>(&event)) {
            const auto lifetime = _subscriptions.target();
            _last_pos = p->_pos;
            const auto bit = 1u << static_cast<unsigned>(p->_btn);
            if ((p->_phase == ev::ptr_phase::up || p->_phase == ev::ptr_phase::cancel) && (_swallow_buttons & bit)) {
                _swallow_buttons &= ~bit;
                _buttons &= ~bit;
                return true;
            }
            auto *target = _buttons ? _capture.get() : hit(gfx::window_to_physical(p->_pos, scale()));
            if (p->_phase == ev::ptr_phase::up || p->_phase == ev::ptr_phase::cancel) {
                _buttons &= ~bit;
                if (!_buttons)
                    _capture = {};
            }
            if (!target)
                return true;
            const auto selected = target->reference();
            if (p->_phase == ev::ptr_phase::down) {
                _capture = selected;
                _buttons |= bit;
                auto *previous = _focus.get();
                if (!previous)
                    previous = this;
                _focus = selected;
                if (previous != target) {
                    previous->dispatch(ev::focus{false});
                    if (lifetime.expired() || _closed)
                        return true;
                    if (selected.get()) {
                        target->dispatch(ev::focus{true});
                        if (lifetime.expired() || _closed)
                            return true;
                    }
                }
            }
            if (auto *previous = _hover.get(); previous && previous != target) {
                previous->dispatch(ev::ptr_leave{});
                if (lifetime.expired() || _closed)
                    return true;
            }
            if (selected.get()) {
                _hover = selected;
                target->dispatch(ev::ptr{p->_phase, target->local(p->_pos), p->_btn});
            }
            return true;
        }
        if (const auto *wheel = std::get_if<ev::wheel>(&event)) {
            auto *target = hit(gfx::window_to_physical(wheel->_pos, scale()));
            target->dispatch(ev::wheel{target->local(wheel->_pos), wheel->_steps});
            return true;
        }
        if (std::holds_alternative<ev::ptr_leave>(event)) {
            if (auto *target = std::exchange(_hover, {}).get()) {
                target->dispatch(event);
                return true;
            }
        }
        if (std::holds_alternative<ev::key>(event) || std::holds_alternative<ev::focus>(event)) {
            if (auto *target = _focus.get(); target && target != this) {
                target->dispatch(event);
                return true;
            }
        }
        return false;
    }
}  // namespace elt::ui
