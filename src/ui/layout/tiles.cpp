#include <elt/ui/layout/tiles.hpp>
#include <limits>

namespace elt::ui {
    namespace {
        // A single pass computes the exact tracks used by both measure and arrange.
        int place_tiles(elt::rect box, int padding, int gap, int columns, layout::children &children, bool arrange) {
            const int px = std::min(padding, box.width() / 2);
            const int py = std::min(padding, box.height() / 2);
            const int width = box.width() - 2 * px;
            const auto count = children.count();
            if (!count || !width)
                return py * 2;
            const int tracks =
                columns ? columns : static_cast<int>(std::min<std::size_t>(count, std::numeric_limits<int>::max()));
            const int hgap = tracks > 1 ? std::min(gap, std::max(0, width - tracks) / (tracks - 1)) : 0;
            const int usable = width - hgap * (tracks - 1);
            const int base = usable / tracks, spare = usable % tracks;
            const int bottom = box._bottom - py;
            int y = box._top + py;
            // Uniform column widths remain the same in a partially filled last row.
            for (std::size_t index = 0; index < count && y < bottom;) {
                if (index)
                    y += std::min(gap, bottom - y);
                const auto n = std::min(count - index, static_cast<std::size_t>(tracks));
                const auto width_at = [=](std::size_t j) {
                    return base + (j < static_cast<std::size_t>(spare) ? 1 : 0);
                };
                int height = 0;
                for (std::size_t j = 0; j < n; ++j)
                    height = std::max(height, children.measure(index + j, {width_at(j), bottom - y})._h);
                if (arrange && height > 0) {
                    int x = box._left + px;
                    for (std::size_t j = 0; j < n; ++j) {
                        const int w = width_at(j);
                        if (w > 0)
                            children.arrange(index + j, {x, y, x + w, y + height});
                        if (j + 1 < n)
                            x += w + hgap;
                    }
                }
                y += height;
                index += n;
            }
            return y - box._top + py;
        }
    }  // namespace

    bool tile_layout::set_padding(int value) noexcept {
        value = std::max(0, value);
        if (_padding == value)
            return false;
        _padding = value;
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    bool tile_layout::set_gap(int value) noexcept {
        value = std::max(0, value);
        if (_gap == value)
            return false;
        _gap = value;
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    void tile_layout::update_columns(int columns) noexcept {
        _columns = columns;
        mark_dirty(core::dirty_flag::layout);
    }

    bool grid::set_columns(int value) noexcept {
        value = std::clamp(value, 1, 256);
        if (value == columns())
            return false;
        update_columns(value);
        return true;
    }

    elt::sz tile_layout::measure(core::ctrl_props, layout::constraints room, layout::measure_ctx,
                                 layout::children &children) const {
        room = {std::max(0, room._max_w), std::max(0, room._max_h)};
        return {room._max_w, place_tiles({0, 0, room._max_w, room._max_h}, _padding, _gap, _columns, children, false)};
    }

    void tile_layout::arrange(elt::rect box, layout::children &children) const {
        place_tiles(box, _padding, _gap, _columns, children, true);
    }
}  // namespace elt::ui
