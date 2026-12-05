#pragma once

#include <elt/core/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <string>
#include <variant>
#include <vector>

namespace elt::gfx {

    // A window frame's drawing commands, not an image or a per-control cache.
    class display_list final : public painter {
        public:
            void fill(elt::rect, color) override;
            void text_centered(elt::rect, std::string_view, color) override;
            void replay(painter &) const;

        private:
            struct fill_cmd {
                    elt::rect _area;
                    color _color;
            };

            struct text_cmd {
                    elt::rect _area;
                    color _color;
                    std::string _text;
            };

            std::vector<std::variant<fill_cmd, text_cmd>> _commands;
    };

}  // namespace elt::gfx
