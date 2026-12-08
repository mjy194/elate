#pragma once

#include <elt/core/node_id.hpp>

namespace elt::core::event::ctrl {
    struct click {
            node_id _source;
    };

    struct value_change {
            node_id _source;
            double _value;
    };
}  // namespace elt::core::event::ctrl
