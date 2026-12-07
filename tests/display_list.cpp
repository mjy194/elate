#include <elt/gfx/display_list.hpp>
#include <stdexcept>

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

            void draw_text(elt::rect area, std::string_view content, color pigment, text_align align) override {
                if (align == text_align::center) {
                    if (area != elt::rect{2, 3, 9, 19} || content != "hello" || pigment._green != 20)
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
}  // namespace

int main() {
    display_list frame;
    frame.pop_clip();  // empty-stack pop is a safe no-op
    {
        const clip_guard clip(frame, {0, 0, 100, 100});
        frame.fill({1, 2, 10, 20}, {10, 0, 0});
        frame.stroke_rect({3, 4, 15, 25}, {0, 0, 30}, 2);
        frame.draw_line({1, 1}, {9, 9}, {40, 0, 0}, 3);
        {
            std::string label = "hello";
            frame.text_centered({2, 3, 9, 19}, label, {0, 20, 0});
            label.assign("different");
        }
        frame.draw_text({0, 0, 50, 20}, "left", {0, 0, 50}, text_align::left);
        frame.draw_text({0, 0, 50, 20}, "right", {60, 0, 0}, text_align::right);
    }

    probe painter;
    frame.replay(painter);
    frame.replay(painter);
    return painter._steps == "[fslcLR][fslcLR]" ? 0 : 1;
}
