#include <elt/ui/layout/column.hpp>

namespace elt::ui {

    bool column::set_padding(int padding) noexcept {
        const int next_padding = std::max(0, padding);
        if (_padding == next_padding)
            return false;
        _padding = next_padding;
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    bool column::set_gap(int gap) noexcept {
        const int next_gap = std::max(0, gap);
        if (_gap == next_gap)
            return false;
        _gap = next_gap;
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    bool column::set_spacing(int padding, int gap) noexcept {
        const int next_padding = std::max(0, padding);
        const int next_gap = std::max(0, gap);
        if (_padding == next_padding && _gap == next_gap)
            return false;
        _padding = next_padding;
        _gap = next_gap;
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    elt::sz column::measure(core::ctrl_props, layout::constraints room, unsigned dpi,
                            layout::children &children) const {
        room = {std::max(0, room._max_w), std::max(0, room._max_h)};
        const int pad = layout::scaled(_padding, dpi);
        const int px = std::min(pad, room._max_w / 2);
        const int py = std::min(pad, room._max_h / 2);
        const int gap = layout::scaled(_gap, dpi);
        const int inner_w = room._max_w - px * 2;
        const int inner_h = room._max_h - py * 2;
        int width = 0, height = 0;
        for (std::size_t i = 0; i < children.count() && height < inner_h; ++i) {
            if (i)
                height += std::min(gap, inner_h - height);
            const auto child = children.measure(i, {inner_w, inner_h - height});
            width = std::max(width, child._w);
            height += child._h;
        }
        return {width + px * 2, height + py * 2};
    }

    void column::arrange(elt::rect bounds, unsigned dpi, layout::children &children) const {
        const int pad = layout::scaled(_padding, dpi);
        const int px = std::min(pad, bounds.width() / 2);
        const int py = std::min(pad, bounds.height() / 2);
        const int left = bounds._left + px, right = bounds._right - px;
        const int bottom = bounds._bottom - py;
        const int gap = layout::scaled(_gap, dpi);
        int y = bounds._top + py;
        for (std::size_t i = 0; i < children.count() && y < bottom; ++i) {
            if (i)
                y += std::min(gap, bottom - y);
            if (y == bottom)
                break;
            const auto child = children.measure(i, {right - left, bottom - y});
            if (child._h == 0)
                continue;
            children.arrange(i, {left, y, right, y + child._h});
            y += child._h;
        }
    }

}  // namespace elt::ui
