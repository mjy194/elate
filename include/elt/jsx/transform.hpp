#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace elt::jsx {
    struct pos {
            std::size_t _line{};
            std::size_t _col{};  // One-based UTF-16 column, matching the viewer's source registry.
    };

    struct diag {
            std::string _file;
            pos _pos;
            std::string _msg;
    };

    struct xform_result {
            std::string _js;
            std::vector<diag> _errs;
            std::vector<pos> _elems;

            explicit operator bool() const noexcept {
                return _errs.empty();
            }
    };

    // Pure ESM-to-ESM xform. Does not access the filesystem, link, or execute JavaScript.
    // The caller supplies the logical filename used by source inspection.
    [[nodiscard]] xform_result xform(std::string_view source, std::string_view filename);
}  // namespace elt::jsx
