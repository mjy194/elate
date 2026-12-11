#pragma once

#include <elt/jsx/transform.hpp>
#include <filesystem>
#include <optional>

namespace elt::build {
    struct mod {
            std::string _id;
            std::string _src;
    };

    struct mod_graph {
            std::string _entry;
            std::vector<mod> _mods;
    };

    struct proj_result {
            mod_graph _graph;
            std::vector<std::filesystem::path> _inputs;  // Also includes unresolved candidates for watchers.
            std::vector<jsx::diag> _errs;

            explicit operator bool() const noexcept {
                return _errs.empty();
            }
    };

    struct bundle_result {
            std::string _js;
            std::vector<jsx::diag> _errs;

            explicit operator bool() const noexcept {
                return _errs.empty();
            }
    };

    // Defaults to the entry's directory. Files outside the root (including symlink targets)
    // and arbitrary npm packages are not loaded. Only static JS/JSX/CSS imports are accepted.
    [[nodiscard]] proj_result load_proj(const std::filesystem::path &entry, const std::filesystem::path &root = {});
    // Emit a standard self-contained JavaScript script, not an Elate-specific container.
    [[nodiscard]] bundle_result bundle(const mod_graph &graph);
    [[nodiscard]] bundle_result bundle(const std::filesystem::path &entry, const std::filesystem::path &root = {});
}  // namespace elt::build
