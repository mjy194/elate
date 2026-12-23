#pragma once

#include <cstdint>
#include <elt/core/node_id.hpp>
#include <elt/core/prop.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace elt::ui::style {

    struct authored_decl {
            std::string _property;
            std::string _raw;
            core::prop_value _value;
    };

    struct resolved_node_style {
            std::map<std::string, core::prop_value, std::less<>> _values;
            std::string _trace_json;
    };

    // Owns loaded stylesheets, per-node class/inline/attribute declarations,
    // and transient Inspector masks/spacing overrides. Computes the effective
    // canonical property bag and optional Inspector source trace for each node.
    class style_engine final {
        public:
            void load_stylesheet(std::string source, std::string filename, bool built_in = false);
            void replace_stylesheets(std::vector<stylesheet_input> sheets);
            void clear_stylesheets();

            void set_node_styles(core::node_id id, std::string class_name,
                                 std::vector<authored_decl> inline_decls,
                                 std::vector<authored_decl> attr_decls);
            void remove_node(core::node_id id);

            resolved_node_style resolve(core::node_id id, bool with_trace);
            bool apply_command(core::node_id id, std::string_view command);

            std::vector<core::node_id> class_nodes() const;
            std::vector<core::node_id> node_ids() const;
            bool has_node(core::node_id id) const noexcept;
            std::uint64_t revision() const noexcept {
                return _revision;
            }

        private:
            struct compiled_decl {
                    std::string _key;
                    std::string _property;
                    std::string _css;
                    std::string _raw;
                    std::string _origin;
                    std::string _file;
                    int _line{};
                    core::prop_value _value;
            };

            struct compiled_rule {
                    std::vector<std::string> _classes;
                    std::vector<compiled_decl> _decls;
            };

            struct mask_entry {
                    std::string _mode;
                    std::string _signature;
            };

            struct override_entry {
                    std::string _property;
                    std::optional<std::string> _from;
                    std::string _signature;
                    core::prop_value _value;
            };

            struct node_record {
                    std::string _class_name;
                    std::vector<std::string> _classes;
                    std::vector<authored_decl> _inline_decls;
                    std::vector<authored_decl> _attrs;
                    std::map<std::string, mask_entry, std::less<>> _masks;
                    std::vector<std::pair<std::string, override_entry>> _overrides;
            };

            struct trace_row {
                    std::string _key;
                    std::string _kind;
                    std::string _origin;
                    std::string _property;
                    std::string _css;
                    std::string _file;
                    int _line{};
                    std::string _raw;
                    core::prop_value _value;
            };

            void recompile();
            std::vector<trace_row> build_authored_rows(const node_record &node) const;
            void prune_and_append_overrides(node_record &node, std::vector<trace_row> &rows) const;

            std::vector<stylesheet_input> _sheets;
            std::vector<compiled_rule> _rules;
            std::map<core::node_id, node_record> _nodes;
            std::uint64_t _revision{};
    };

}  // namespace elt::ui::style
