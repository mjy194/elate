#pragma once

#include <elt/fund/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <string>
#include <variant>
#include <vector>

namespace elt::gfx {

    // A window frame's drawing commands, not an image or a per-control cache.
    class display_list final : public painter {
        public:
            void fill(fund::rect, color) override;
            void text_centered(fund::rect, std::string_view, color) override;
            void replay(painter &) const;

        private:
            struct fill_cmd {
                    fund::rect _area;
                    color _color;
            };

            struct text_cmd {
                    fund::rect _area;
                    color _color;
                    std::string _text;
            };

            std::vector<std::variant<fill_cmd, text_cmd>> _commands;
    };

}  // namespace elt::gfx
