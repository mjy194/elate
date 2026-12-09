#include <elt/gfx/display_list.hpp>
#include <limits>
#include <stdexcept>

#include "suite.hpp"

using namespace elt::gfx;

namespace {
    class probe final : public painter {
        public:
            void fill(elt::rect area, color pigment) override {
                if (area != elt::rect{1, 2, 10, 20} || pigment._red != 10)
                    throw std::logic_error("incorrect fill command");
                _steps += 'f';
            }

            void stroke_rect(elt::rect area, color pigment, int width) override {
                if (area != elt::rect{3, 4, 15, 25} || pigment._blue != 30 || width != 2)
                    throw std::logic_error("incorrect stroke_rect command");
                _steps += 's';
            }

            void draw_line(elt::pt from, elt::pt to, color pigment, int width) override {
                if (from != elt::pt{1, 1} || to != elt::pt{9, 9} || pigment._red != 40 || width != 3)
                    throw std::logic_error("incorrect draw_line command");
                _steps += 'l';
            }

            void draw_text(elt::rect area, std::string_view content, color pigment, text_align align,
                           font_desc font) override {
                if (align == text_align::center) {
                    if (area != elt::rect{2, 3, 9, 19} || content != "hello" || pigment._green != 20 ||
                        font != font_desc{18, font_weight::bold})
                        throw std::logic_error("incorrect or borrowed centered text command");
                    _steps += 'c';
                } else if (align == text_align::left) {
                    if (area != elt::rect{0, 0, 50, 20} || content != "left" || pigment._blue != 50)
                        throw std::logic_error("incorrect left text command");
                    _steps += 'L';
                } else {
                    if (area != elt::rect{0, 0, 50, 20} || content != "right" || pigment._red != 60)
                        throw std::logic_error("incorrect right text command");
                    _steps += 'R';
                }
            }

            void push_clip(elt::rect area) override {
                if (area != elt::rect{0, 0, 100, 100})
                    throw std::logic_error("incorrect push_clip command");
                _steps += '[';
            }

            void pop_clip() noexcept override {
                _steps += ']';
            }

            std::string _steps;
    };

    class scaled_probe final : public painter {
        public:
            void fill(elt::rect area, color) override {
                _last_rect = area;
            }

            void fill_round_rect(elt::rect area, color, int radius) override {
                _last_rect = area;
                _last_width = radius;
            }

            void stroke_rect(elt::rect area, color, int width) override {
                _last_rect = area;
                _last_width = width;
            }

            void draw_line(elt::pt, elt::pt, color, int width) override {
                _last_width = width;
            }

            void draw_text(elt::rect area, std::string_view, color, text_align, font_desc font) override {
                _last_rect = area;
                _last_font = font;
            }

            void push_clip(elt::rect area) override {
                _last_rect = area;
            }

            void pop_clip() noexcept override {}

            elt::rect _last_rect{};
            int _last_width{};
            font_desc _last_font{};
    };
}  // namespace

int elt::test::run_display_list() {
    display_list frame;
    frame.pop_clip();  // empty-stack pop is a safe no-op
    {
        const clip_guard clip(frame, {0, 0, 100, 100});
        frame.fill({1, 2, 10, 20}, {10, 0, 0});
        frame.stroke_rect({3, 4, 15, 25}, {0, 0, 30}, 2);
        frame.draw_line({1, 1}, {9, 9}, {40, 0, 0}, 3);
        {
            std::string label = "hello";
            frame.text_centered({2, 3, 9, 19}, label, {0, 20, 0}, {18, font_weight::bold});
            label.assign("different");
        }
        frame.draw_text({0, 0, 50, 20}, "left", {0, 0, 50}, text_align::left);
        frame.draw_text({0, 0, 50, 20}, "right", {60, 0, 0}, text_align::right);
    }

    probe painter;
    frame.replay(painter);
    frame.replay(painter);
    if (painter._steps != "[fslcLR][fslcLR]")
        return 1;

    scaled_probe sp;
    scaled_painter scaled(sp, 1.5f, {0, 32});
    scaled.fill({10, 10, 20, 30}, {0, 0, 0});
    if (sp._last_rect != elt::rect{15, 47, 30, 77})
        return 1;
    scaled.draw_text({0, 0, 40, 20}, "hi", {0, 0, 0}, text_align::left,
                     {14, font_weight::semibold, font_family::headline});
    if (sp._last_font != font_desc{21, font_weight::semibold, font_family::headline})
        return 1;
    scaled.stroke_rect({0, 0, 10, 10}, {0, 0, 0}, std::numeric_limits<int>::max());
    if (sp._last_width != std::numeric_limits<int>::max())
        return 1;

    display_list rounded;
    rounded.fill_round_rect({10, 10, 90, 34}, {0, 0, 0}, 12);
    rounded.replay(scaled);
    if (sp._last_rect != elt::rect{15, 47, 135, 83} || sp._last_width != 18)
        return 1;

    // Verify exact paint/hit edge consistency at non-integer scales (1.25x and 1.5x).
    for (const float factor : {1.25f, 1.5f}) {
        const int offset = 32;
        const elt::rect logical{1, 1, 17, 13};
        scaled_painter check_painter(sp, factor, {0, offset});
        check_painter.fill(logical, {0, 0, 0});
        const elt::rect phys = sp._last_rect;
        for (int py = offset; py <= phys._bottom + 2; ++py) {
            for (int px = 0; px <= phys._right + 2; ++px) {
                const bool painted = phys.contains({px, py});
                const elt::pt mapped{unscale_coord(px, factor), unscale_coord(py, factor, offset)};
                if (logical.contains(mapped) != painted)
                    return 1;
            }
        }
    }

    return 0;
}
