#pragma once

#include <elt/fund/geometry.hpp>
#include <elt/runtime/quickjs_host.hpp>
#include <elt/ui/controls/btn.hpp>

namespace elt::example::counter {

    inline constexpr gfx::color surface{248, 249, 252};

    inline void paint_page(gfx::painter &painter, fund::rect client, const ui::ctrl_scene &scene) {
        painter.fill(client, surface);
        scene.paint(painter);
    }

    // Inspection helper for the native smoke tests, not used in production painting or input.
    struct observed_ctrl {
            core::node_id _id{};
            core::node_kind _kind{};
            fund::rect _rect{};
            std::string _text;
    };

    inline std::vector<observed_ctrl> observe(runtime::quickjs_host &host) {
        using core::node_kind;
        std::vector<observed_ctrl> result;
        for (const auto &placed : host.controls().frame()) {
            const auto *state = host.uitree().inspect(placed._id);
            if (!state || state->_kind == node_kind::view || state->_kind == node_kind::column)
                continue;
            result.push_back({placed._id, state->_kind, placed._bounds, state->_text});
        }
        return result;
    }

}  // namespace elt::example::counter
