#include <elt/gfx/display_list.hpp>
#include <stdexcept>

using namespace elt::gfx;

namespace {
    class probe final : public painter {
        public:
            void fill(elt::fund::rect area, color pigment) override {
                if (area != elt::fund::rect{1, 2, 10, 20} || pigment._red != 10)
                    throw std::logic_error("incorrect fill command");
                _steps += 'f';
            }

            void text_centered(elt::fund::rect area, std::string_view content, color pigment) override {
                if (area != elt::fund::rect{2, 3, 9, 19} || content != "hello" || pigment._green != 20)
                    throw std::logic_error("incorrect or borrowed text command");
                _steps += 't';
            }

            std::string _steps;
    };
}  // namespace

int main() {
    display_list frame;
    frame.fill({1, 2, 10, 20}, {10, 0, 0});
    {
        std::string label = "hello";
        frame.text_centered({2, 3, 9, 19}, label, {0, 20, 0});
        label.assign("different");
    }

    probe painter;
    frame.replay(painter);
    frame.replay(painter);
    return painter._steps == "ftft" ? 0 : 1;
}
