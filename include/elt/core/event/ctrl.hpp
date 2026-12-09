#pragma once

#include <elt/core/node_id.hpp>
#include <optional>

namespace elt::core::event::ctrl {
    struct click {
            node_id _source;
    };

    struct value_change {
            node_id _source;
            double _value;
            std::optional<double> _y{};
    };
}  // namespace elt::core::event::ctrl
