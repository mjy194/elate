#include <elt/runtime/react_view.hpp>

#include <cmath>
#include <elt/gfx/painter.hpp>
#include <elt/runtime/react_panel.hpp>
#include <stdexcept>

namespace elt::runtime {
    void react_view::mount(std::unique_ptr<react_host> candidate) {
        if (!candidate || candidate->committing())
            throw std::invalid_argument("embedded React view requires a committed host");
        static_cast<void>(candidate->take_window_decor());
        invalidate_layout();
        _host = std::move(candidate);
    }

    void react_view::clear() noexcept {
        invalidate_layout();
        _host.reset();
    }

    bool react_view::ready() const noexcept {
        return _host && !_host->committing();
    }

    std::optional<std::chrono::milliseconds> react_view::next_task_delay() const {
        return _host ? _host->next_task_delay() : std::nullopt;
    }

    bool react_view::drain_ready_tasks() {
        if (!_host)
            return false;
        const auto tree = _host->uitree().revision();
        const auto inspection = _host->inspection_revision();
        _host->drain_ready_tasks();
        return tree != _host->uitree().revision() || inspection != _host->inspection_revision();
    }

    void react_view::invalidate_layout() noexcept {
        _size.reset();
    }

    bool react_view::layout(elt::sz size, float scale, const gfx::text_measurer *measure) {
        if (!std::isfinite(scale) || scale <= 0)
            throw std::invalid_argument("invalid embedded React view scale");
        if (!ready() || size._w <= 0 || size._h <= 0) {
            invalidate_layout();
            return false;
        }
        const auto revision = _host->uitree().revisions()._layout;
        if (_size == size && _scale == scale && _layout_revision == revision)
            return false;
        invalidate_layout();
        _host->controls().layout({0, 0, size._w, size._h}, measure);
        _host->input().reconcile();
        _size = size;
        _scale = scale;
        _layout_revision = revision;
        return true;
    }

    void react_view::paint(gfx::painter &target, elt::pt origin_px) const {
        if (!ready() || !_size)
            return;
        gfx::scaled_painter local(target, _scale, origin_px);
        const gfx::clip_guard clip(local, {0, 0, _size->_w, _size->_h});
        _host->controls().paint(local, _host->input().visuals());
    }

    std::span<const ui::arranged_ctrl> react_view::frame() const noexcept {
        if (!ready() || !_size)
            return {};
        return _host->controls().frame();
    }

    bool react_view::pointer(ui::ptr_phase phase, elt::pt position) {
        return ready() && (_size || phase == ui::ptr_phase::cancel) &&
               react_scene_adapter(*_host).pointer(phase, position);
    }

    bool react_view::hover(std::optional<elt::pt> position) {
        return ready() && (_size || !position) && react_scene_adapter(*_host).hover(position);
    }

    bool react_view::key(const core::input::key_event &event) {
        return ready() && _size && react_scene_adapter(*_host).key(event);
    }

    bool react_view::focus(bool active) {
        return ready() && react_scene_adapter(*_host).focus(active);
    }
}  // namespace elt::runtime
