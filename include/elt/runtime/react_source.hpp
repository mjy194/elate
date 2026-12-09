#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace elt::runtime {

    // The path is a display label only. Text is the snapshot embedded in the opened Viewer bundle.
    // There is no path-to-filesystem or editor launch in this API.
    struct react_source_file {
            std::string _path;
            std::string _text;
            std::vector<std::uint32_t> _starts;

            std::string_view line(int one_based) const noexcept {
                if (one_based <= 0 || static_cast<std::size_t>(one_based) > _starts.size())
                    return {};
                const auto pos = _starts[one_based - 1];
                const auto end =
                    static_cast<std::size_t>(one_based) == _starts.size() ? _text.size() : _starts[one_based];
                auto result = std::string_view{_text}.substr(pos, end - pos);
                if (result.ends_with('\n'))
                    result.remove_suffix(1);
                if (result.ends_with('\r'))
                    result.remove_suffix(1);
                if (result.ends_with("\xe2\x80\xa8") || result.ends_with("\xe2\x80\xa9"))
                    result.remove_suffix(3);
                return result;
            }

            bool jsx_at(int row, int column) const noexcept {
                if (column <= 0)
                    return false;
                const auto text = line(row);
                int coordinate = 1;
                for (std::size_t pos = 0; pos < text.size();) {
                    const auto b = static_cast<unsigned char>(text[pos]);
                    if (coordinate >= column)
                        return coordinate == column && b == '<';
                    pos += b < 0x80 ? 1U : b < 0xe0 ? 2U : b < 0xf0 ? 3U : 4U;
                    coordinate += b < 0xf0 ? 1 : 2;
                }
                return false;
            }
    };

    struct react_source_location {
            int _file;
            int _line;
            int _column;
    };

}  // namespace elt::runtime
