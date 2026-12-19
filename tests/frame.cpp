#include <cmath>
#include <elt/ui/layout/constraints.hpp>
#include <vector>
#include <elt/ui/frame.hpp>
#include <stdexcept>

#include "suite.hpp"

using namespace elt;

void require(bool condition) {
    if (!condition)
        throw std::logic_error("window chrome test failed");
}

namespace {
    class font_probe final : public gfx::painter {
        public:
            std::vector<int> _sizes;

            void fill(elt::rect, gfx::color) override {}
            void stroke_rect(elt::rect, gfx::color, int) override {}
            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect, std::string_view, gfx::color, gfx::text_align, gfx::font_desc font) override {
                _sizes.push_back(font._size_dp);
            }

            void push_clip(elt::rect) override {}
            void pop_clip() noexcept override {}
    };
}  // namespace

int elt::test::run_frame() {
    using ui::wnd_action;
    using ui::wnd_hit;
    const ui::frame all(340, 235, 32, {true, true, true, true}, false);
    require(all.action_at(330, 10) == wnd_action::close);
    require(all.action_at(298, 10) == wnd_action::maximize_restore);
    require(all.action_at(266, 10) == wnd_action::minimize);
    require(all.hit(330, 10) == wnd_hit::client);
    require(all.hit(100, 10) == wnd_hit::drag);
    require(all.hit(0, 0) == wnd_hit::top_left);
    require(all.hit(339, 234) == wnd_hit::bottom_right);
    require(all.hit(100, 40) == wnd_hit::client);
    require(all.content_top() == 32);
    const ui::frame tiled(340, 235, 32, {}, false);
    require(tiled.action_at(330, 10) == wnd_action::close);
    require(!tiled.action_at(298, 10));
    require(tiled.hit(100, 10) == wnd_hit::client);
    const ui::frame maximized(340, 235, 32, {true, true, true, true}, true);
    require(maximized.hit(0, 0) == wnd_hit::drag);
    require(maximized.hit(339, 234) == wnd_hit::client);

    font_probe p1x, p2x;
    all.paint(p1x, "Elate", std::nullopt);
    const ui::frame hi_dpi(680, 470, 64, {true, true, true, true}, false);
    hi_dpi.paint(p2x, "Elate", std::nullopt);
    require(!p1x._sizes.empty() && p1x._sizes.size() == p2x._sizes.size());
    for (const int sz : p1x._sizes)
        require(sz == 14);
    for (const int sz : p2x._sizes)
        require(sz == 28);

    struct scale_case {
            float _device;
            float _ui;
    };
    for (const auto [dev, ui] :
         {scale_case{1.0f, 1.0f}, scale_case{1.5f, 1.0f}, scale_case{1.5f, 1.25f}, scale_case{1.25f, 0.75f}}) {
        const unsigned dpi = static_cast<unsigned>(std::lround(dev * 96.0f));
        const ui::frame chrome(static_cast<int>(std::lround(640.0f * dev)),
                               static_cast<int>(std::lround(480.0f * dev)), ui::layout::scaled(32, dpi),
                               {true, true, true, true}, false);
        const int top_px = chrome.content_top();
        const float eff = dev * ui;

        // First physical pixel below the custom 32dp titlebar maps to UI logical Y=0;
        // last physical pixel inside the titlebar maps to Y=-1.
        const elt::ptf content_top_pos{12.0f, static_cast<float>(top_px) / dev};
        const elt::ptf in_bar_pos{12.0f, static_cast<float>(top_px - 1) / dev};
        require(gfx::window_to_ui(content_top_pos, dev, ui, {0, top_px})._y == 0);
        require(gfx::window_to_ui(in_bar_pos, dev, ui, {0, top_px})._y == -1);

        // Every physical pixel painted for a control box [24, 62) in content space round-trips back into [24, 62).
        const int px_top = gfx::scale_coord(24, eff, top_px);
        const int px_bottom = gfx::scale_coord(62, eff, top_px);
        require(px_bottom > px_top);
        require(gfx::window_to_ui({0.0f, static_cast<float>(px_top - 1) / dev}, dev, ui, {0, top_px})._y == 23);
        for (int py = px_top; py < px_bottom; ++py) {
            const int mapped = gfx::window_to_ui({0.0f, static_cast<float>(py) / dev}, dev, ui, {0, top_px})._y;
            require(mapped >= 24 && mapped < 62);
        }
        require(gfx::window_to_ui({0.0f, static_cast<float>(px_bottom) / dev}, dev, ui, {0, top_px})._y == 62);
    }
    return 0;
}
