#pragma once

#include <filesystem>
#include <optional>

namespace elt::viewer {
    // Returns no path on cancel. Linux uses an in-process X11 picker.
    std::optional<std::filesystem::path> pick_bundle(const std::filesystem::path &current);
}  // namespace elt::viewer
