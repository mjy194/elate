#pragma once

#include <tree_sitter/api.h>

#include <elt/jsx/transform.hpp>
#include <memory>
#include <stdexcept>
#include <utility>

extern "C" const TSLanguage *tree_sitter_javascript();

namespace elt::compiler {
    inline constexpr std::size_t source_limit = 1024 * 1024;

    using node = TSNode;

    inline bool present(node n) {
        return !ts_node_is_null(n);
    }

    inline std::string_view kind(node n) {
        return ts_node_type(n);
    }

    inline node field(node n, std::string_view name) {
        return ts_node_child_by_field_name(n, name.data(), static_cast<std::uint32_t>(name.size()));
    }

    inline unsigned begin(node n) {
        return ts_node_start_byte(n);
    }

    inline unsigned end(node n) {
        return ts_node_end_byte(n);
    }

    inline std::string_view bytes(std::string_view source, node n) {
        return source.substr(begin(n), end(n) - begin(n));
    }

    inline jsx::pos position(node n) {
        const auto point = ts_node_start_point(n);
        return {point.row + 1ull, point.column + 1ull};
    }

    inline jsx::pos utf16_column(std::string_view source, jsx::pos byte_position, std::size_t offset) {
        if (!byte_position._col || offset + 1 < byte_position._col || offset > source.size())
            return byte_position;
        const auto start = offset + 1 - byte_position._col;
        std::size_t column = 1;
        for (const auto ch : source.substr(start, byte_position._col - 1)) {
            const auto byte = static_cast<unsigned char>(ch);
            if ((byte & 0xc0) != 0x80)
                column += byte >= 0xf0 ? 2 : 1;
        }
        return {byte_position._line, column};
    }

    inline jsx::pos source_position(std::string_view source, node n) {
        return utf16_column(source, position(n), begin(n));
    }

    struct failure : std::runtime_error {
            jsx::pos _pos;
            std::size_t _offset;

            failure(node n, std::string message)
                : std::runtime_error(std::move(message)), _pos(position(n)), _offset(begin(n)) {}
    };

    // Tree traversal is bounded before recursive walkers run.
    inline void validate(node root) {
        std::vector<std::pair<node, unsigned>> pending{{root, 0}};
        while (!pending.empty()) {
            auto [n, depth] = pending.back();
            pending.pop_back();
            if (depth > 256)
                throw failure(n, "JavaScript nesting exceeds 256 levels");
            if (ts_node_is_error(n) || ts_node_is_missing(n))
                throw failure(n, std::string("Invalid JavaScript/JSX near ") + ts_node_type(n));
            for (auto i = ts_node_named_child_count(n); i > 0; --i)
                pending.emplace_back(ts_node_named_child(n, i - 1), depth + 1);
        }
        if (ts_node_has_error(root))
            throw failure(root, "Invalid JavaScript/JSX");
    }

    class syntax {
        public:
            explicit syntax(std::string_view source, std::size_t limit = source_limit) {
                if (source.size() > limit || source.find('\0') != std::string_view::npos)
                    throw std::runtime_error("Module exceeds the size limit or contains a NUL byte");
                std::unique_ptr<TSParser, decltype(&ts_parser_delete)> parser(ts_parser_new(), ts_parser_delete);
                if (!parser || !ts_parser_set_language(parser.get(), tree_sitter_javascript()))
                    throw std::runtime_error("Could not initialize JavaScript/JSX parser");
                _tree.reset(ts_parser_parse_string(parser.get(), nullptr, source.data() ? source.data() : "",
                                                   static_cast<std::uint32_t>(source.size())));
                if (!_tree)
                    throw std::runtime_error("Could not parse JavaScript/JSX");
                validate(root());
            }

            node root() const {
                return ts_tree_root_node(_tree.get());
            }

        private:
            std::unique_ptr<TSTree, decltype(&ts_tree_delete)> _tree{nullptr, ts_tree_delete};
    };

    std::string quote(std::string_view value);
}  // namespace elt::compiler
