#pragma once

#include <algorithm>
#include <string_view>

namespace elt::viewer {
    // The source registry uses one-based UTF-16 columns. Slice only at actual UTF-8 code point boundaries.
    inline std::string_view source_slice(std::string_view text, int skip, int width) {
        std::size_t pos{};
        const auto advance = [&](int columns) {
            for (int consumed = 0; pos < text.size() && consumed < columns;) {
                const auto b = static_cast<unsigned char>(text[pos]);
                const std::size_t bytes = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
                pos += std::min(bytes, text.size() - pos);
                consumed += bytes == 4 ? 2 : 1;
            }
        };
        advance(std::max(0, skip));
        const auto begin = pos;
        advance(std::max(0, width));
        return text.substr(begin, pos - begin);
    }
}  // namespace elt::viewer
