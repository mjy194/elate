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
                    : _uitree(tree), _frame(frame), _ctx(ctx), _parent(parent), _enabled(enabled), _bounded(bounded) {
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
                                  layout::measure_ctx ctx, elt::rect bounds, bool enabled, bool bounded = false,
                                  bool allow_boundary_children = false) {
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
                    if (!content.empty() && (!object->scene_boundary() || allow_boundary_children)) {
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
        child_pass::place(_uitree, _root, next, {measurer}, viewport, true, false, _include_root_boundary);
        _frame.swap(next);
    }

    void ctrl_scene::paint(gfx::painter &painter, scene_visuals visuals) const {
        for (const auto &entry : _frame) {
            const auto *state = _uitree.inspect(entry._id);
            if (const auto *object = as_ui_ctrl(_uitree.control(entry._id)); state && object) {
                auto style = object->style();
                const bool is_focused = visuals._focused == entry._id;
                if (style._hover_border && entry._enabled &&
                    (is_focused || (visuals._hover && entry._bounds.contains(*visuals._hover))))
                    style._border = *style._hover_border;
                const ctrl_props props{state->_text, entry._enabled, is_focused};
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

    std::optional<node_id> ctrl_scene::hit_test(elt::pt pos) const {
        for (auto it = _frame.rbegin(); it != _frame.rend(); ++it) {
            if (it->_bounds.contains(pos))
                return it->_id;
        }
        return std::nullopt;
    }

}  // namespace elt::ui
