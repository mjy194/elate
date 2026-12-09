#pragma once
#include <cstdint>
#include <elt/core/node_id.hpp>
#include <optional>

namespace elt::viewer {
    // A callback can outlive a source bundle or the active color field. Node IDs alone
    // are only unique within one host. A rejected stale result must not disarm the next pick.
    struct sample_guard {
            std::uint64_t _request{}, _epoch{};
            core::node_id _target{};

            bool matches(std::uint64_t request, std::uint64_t epoch,
                         std::optional<core::node_id> target) const noexcept {
                return request && request == _request && epoch == _epoch && target == _target;
            }
    };
}  // namespace elt::viewer
