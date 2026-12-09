#pragma once

#include <filesystem>
#include <optional>

namespace elt::viewer {
    // Returns no path on cancel. The Linux backend uses an installed desktop chooser.
    std::optional<std::filesystem::path> pick_bundle();
}  // namespace elt::viewer
