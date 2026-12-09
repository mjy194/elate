#include "paint_style.hpp"

namespace elt::ui {

    void paint_style(gfx::painter &p, elt::rect box, const core::ctrl_style &style) {
        if (box.empty())
            return;
        // A CSS border can consume the last odd pixel of a narrow box. Such a box has no interior.
        if (style.layout_border() > 0 && layout::inset_box(box, style.layout_border()).empty()) {
            if (style._background && style._border._alpha != 255)
                p.fill_round_rect(box, *style._background, style._radius);
            if (style._border._alpha)
                p.fill_round_rect(box, style._border, style._radius);
            return;
        }
        const int border = std::clamp(style._border_width, 0, std::min(box.width(), box.height()) / 2);
        // With two opaque layers, draw the outside contour only once to preserve its antialiasing.
        if (border && style._border._alpha == 255 && style._background && style._background->_alpha == 255) {
            p.fill_round_rect(box, style._border, style._radius);
            const elt::rect inside{box._left + border, box._top + border, box._right - border, box._bottom - border};
            p.fill_round_rect(inside, *style._background, std::max(0, style._radius - border));
            return;
        }
        if (style._background)
            p.fill_round_rect(box, *style._background, style._radius);
        if (!border || !style._border._alpha)
            return;
        // The border is a ring, never a solid underlay behind a translucent interior.
        if (style._radius > 0)
            p.stroke_round_rect(box, style._border, style._radius, border);
        else
            p.stroke_rect(box, style._border, border);
    }
}  // namespace elt::ui
