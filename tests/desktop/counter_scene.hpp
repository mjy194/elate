#pragma once

#include <elt/core/geom.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/ctrl/btn.hpp>

namespace elt::example::counter {

    inline constexpr gfx::color surface{248, 249, 252};

    inline void paint_page(gfx::painter &painter, elt::rect client, const ui::ctrl_scene &scene) {
        painter.fill(client, surface);
        scene.paint(painter);
    }

    // Inspection helper for the native smoke tests, not used in production painting or input.
    struct observed_ctrl {
            core::node_id _id{};
            std::string _type;
            elt::rect _rect{};
            std::string _text;
    };

    inline std::vector<observed_ctrl> observe(runtime::react_host &host) {
        std::vector<observed_ctrl> result;
        const auto &tree = host.uitree();
        for (const auto &placed : host.controls().frame()) {
            const auto *state = tree.inspect(placed._id);
            const auto type = tree.type_name(placed._id);
            if (!state || type == "view" || type == "column")
                continue;
            result.push_back({placed._id, std::string(type), placed._bounds, state->_text});
        }
        return result;
    }

}  // namespace elt::example::counter
