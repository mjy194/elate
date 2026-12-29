#include "link.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "js/engine.hpp"
#include "syntax.hpp"

namespace elt::compiler {
    namespace {
        using table = std::map<std::string, std::size_t, std::less<>>;

        struct reference {
                std::size_t _module{};
                std::optional<std::string> _name;  // No name means the module namespace.
        };

        struct definition {
                std::string _name;
                std::string _local;
                std::optional<reference> _import;
        };

        struct imported {
                std::string _local;
                reference _target;
        };

        struct record {
                std::string _id, _body, _helper;
                std::vector<std::size_t> _dependencies;
                std::vector<imported> _imports;
                std::vector<definition> _exports;
                bool _anonymous_default_function{};
        };

        struct diagnostic_error {
                jsx::diag _value;
        };

        std::vector<node> children(node n, bool unnamed = false) {
            std::vector<node> out;
            const auto count = unnamed ? ts_node_child_count(n) : ts_node_named_child_count(n);
            for (unsigned i = 0; i < count; ++i) {
                const auto ch = unnamed ? ts_node_child(n, i) : ts_node_named_child(n, i);
                if (!ts_node_is_extra(ch))
                    out.push_back(ch);
            }
            return out;
        }

        node first_of(node n, std::string_view type) {
            for (const auto ch : children(n))
                if (kind(ch) == type)
                    return ch;
            return {};
        }

        bool token(node n, std::string_view type) {
            for (const auto ch : children(n, true))
                if (kind(ch) == type)
                    return true;
            return false;
        }

        class module_linker {
            public:
                module_linker(const build::mod &input, const table &ids) : _input(input), _ids(ids) {
                    _out._id = input._id;
                    _out._helper = "__eltelem";
                    while (_input._src.find(_out._helper) != std::string_view::npos)
                        _out._helper += '_';
                }

                record parse() {
                    try {
                        const syntax tree(_input._src, 4 * 1024 * 1024);
                        guard_module(tree.root(), false, false, false);
                        for (const auto n : children(tree.root()))
                            if (kind(n) == "import_statement")
                                each_import(n, [&](std::string local, std::optional<std::string>, node) {
                                    _call_names.insert(std::move(local));
                                });
                        find_calls(tree.root());
                        std::size_t offset{};
                        for (const auto n : children(tree.root())) {
                            const auto type = kind(n);
                            _out._body += std::string_view(_input._src).substr(offset, begin(n) - offset);
                            if (type == "import_statement") {
                                import(n);
                                _out._body += ';';
                            } else if (type == "export_statement") {
                                _out._body += export_statement(n);
                            } else if (type != "hash_bang_line") {
                                _out._body += body(begin(n), end(n));
                            }
                            offset = end(n);
                        }
                        _out._body += std::string_view(_input._src).substr(offset);
                        for (const auto &name : _local_imports)
                            if (_bindings.contains(name))
                                throw failure(tree.root(), "Imported binding redeclared: " + name);
                        for (const auto &exp : _out._exports)
                            if (!exp._import && !_bindings.contains(exp._local) && !_local_imports.contains(exp._local))
                                throw failure(tree.root(), "Exported binding is not defined: " + exp._local);
                        std::ranges::sort(_out._exports, {}, &definition::_name);
                        return std::move(_out);
                    } catch (const failure &error) {
                        throw diagnostic_error{
                            {_input._id, utf16_column(_input._src, error._pos, error._offset), error.what()}};
                    } catch (const std::exception &error) {
                        throw diagnostic_error{{_input._id, {}, error.what()}};
                    }
                }

            private:
                std::string_view raw(node n) const {
                    return bytes(_input._src, n);
                }

                std::string identifier(node n) const {
                    if (!present(n) || kind(n) == "string" || raw(n).find('\\') != std::string_view::npos)
                        throw failure(present(n) ? n : _last, "Escaped or string module export names are unsupported");
                    return std::string(raw(n));
                }

                void guard_module(node n, bool inside_function, bool own_arguments, bool inside_static_block) {
                    const auto type = kind(n);
                    const auto function = type == "function_declaration" || type == "function_expression" ||
                                          type == "generator_function" || type == "generator_function_declaration" ||
                                          type == "method_definition";
                    const auto has_function = inside_function || function || type == "arrow_function";
                    const auto has_arguments = own_arguments || function;
                    // A class static block has its own var scope; it isn't an ESM binding.
                    const auto has_static_block = inside_static_block || type == "class_static_block";
                    if (!has_function &&
                        (type == "await_expression" || type == "return_statement" || type == "yield_expression" ||
                         (type == "for_in_statement" && token(n, "await"))))
                        throw failure(n, "Top-level await, yield or return is unsupported in a standard Elate bundle");
                    const auto parent = ts_node_parent(n);
                    const auto top =
                        present(parent) && (kind(parent) == "program" || kind(parent) == "export_statement");
                    if ((type == "import_statement" || type == "export_statement") && !top)
                        throw failure(n, "Module declarations must be at the top level");
                    if (type == "using_declaration")
                        throw failure(n, "Explicit resource management is unsupported");
                    if (type == "identifier" && raw(n).find('\\') != std::string_view::npos)
                        throw failure(n, "Escaped identifiers are unsupported in a standard Elate bundle");
                    if (!inside_function && !inside_static_block &&
                        (type == "variable_declaration" || (top && type == "lexical_declaration"))) {
                        std::vector<std::string> names;
                        for (const auto item : children(n))
                            if (kind(item) == "variable_declarator")
                                pattern(field(item, "name"), names);
                        _bindings.insert(names.begin(), names.end());
                    } else if (top && (type == "function_declaration" || type == "generator_function_declaration" ||
                                       type == "class_declaration")) {
                        if (const auto name = field(n, "name"); present(name))
                            _bindings.insert(identifier(name));
                    }
                    if (type == "meta_property" && raw(n).starts_with("import"))
                        throw failure(n, "import.meta is unsupported in a standard Elate bundle");
                    if (type == "identifier" && !has_arguments && raw(n) == "arguments")
                        throw failure(n, "Module-scope arguments is unsupported");
                    if (type == "import_attribute")
                        throw failure(n, "Import attributes are unsupported");
                    if (type == "call_expression") {
                        const auto fn = field(n, "function");
                        if (present(fn) && kind(fn) == "import")
                            throw failure(n, "Dynamic import is unsupported");
                    }
                    for (const auto ch : children(n))
                        guard_module(ch, has_function, has_arguments, has_static_block);
                }

                std::size_t dependency(node path) {
                    const auto in = raw(path);
                    std::optional<std::size_t> first;
                    if (in.size() > 2 && (in.front() == '\'' || in.front() == '"') && in.front() == in.back()) {
                        const auto inner = in.substr(1, in.size() - 2);
                        if (const auto found = _ids.find(inner); found != _ids.end())
                            first = found->second;
                        if (!first && in.front() == '"')
                            for (const auto &[id, index] : _ids)
                                if (quote(id) == in) {
                                    first = index;
                                    break;
                                }
                    }
                    if (!first)
                        throw failure(path, "Static dependency is not in the Elate module graph");
                    if (std::ranges::find(_out._dependencies, *first) == _out._dependencies.end())
                        _out._dependencies.push_back(*first);
                    return *first;
                }

                void add_import(std::string local, reference ref, node at) {
                    if (local == "arguments" || local == "eval")
                        throw failure(at, "Invalid strict module binding: " + local);
                    if (!_local_imports.insert(local).second)
                        throw failure(at, "Duplicate import binding: " + local);
                    _out._imports.push_back({std::move(local), std::move(ref)});
                }

                template <class f>
                void each_import(node n, f visit) {
                    _last = n;
                    const auto clause = first_of(n, "import_clause");
                    if (!present(clause))
                        return;
                    for (const auto ch : children(clause)) {
                        const auto type = kind(ch);
                        if (type == "identifier") {
                            visit(identifier(ch), std::string("default"), ch);
                        } else if (type == "namespace_import") {
                            visit(identifier(first_of(ch, "identifier")), std::nullopt, ch);
                        } else if (type == "named_imports") {
                            for (const auto spec : children(ch)) {
                                const auto name = identifier(field(spec, "name"));
                                const auto alias = field(spec, "alias");
                                visit(present(alias) ? identifier(alias) : name, name, spec);
                            }
                        }
                    }
                }

                void import(node n) {
                    const auto module = dependency(field(n, "source"));
                    each_import(n, [&](std::string local, std::optional<std::string> name, node where) {
                        add_import(std::move(local), {module, std::move(name)}, where);
                    });
                }

                // An object environment supplies live reads but normally also supplies a
                // receiver to bare calls. Module imports are lexical bindings: f() and f`x`
                // must have no receiver. A shadowing local already has the same semantics.
                void find_calls(node n) {
                    if (kind(n) == "call_expression") {
                        const auto fn = field(n, "function");
                        auto inner = fn;
                        while (present(inner) && kind(inner) == "parenthesized_expression") {
                            const auto named = children(inner);
                            if (named.size() != 1)
                                break;
                            inner = named.front();
                        }
                        if (present(inner) && kind(inner) == "identifier" && _call_names.contains(raw(inner)))
                            _calls.emplace(begin(fn), end(fn));
                    }
                    for (const auto ch : children(n))
                        find_calls(ch);
                }

                std::string body(std::size_t start, std::size_t stop) const {
                    std::string out;
                    auto offset = start;
                    for (auto call = _calls.lower_bound(start); call != _calls.end() && call->first < stop; ++call) {
                        const auto [first, last] = *call;
                        out += std::string_view(_input._src).substr(offset, first - offset);
                        out += "(0," + std::string(std::string_view(_input._src).substr(first, last - first)) + ")";
                        offset = last;
                    }
                    out += std::string_view(_input._src).substr(offset, stop - offset);
                    return out;
                }

                void add_export(std::string name, std::string local, std::optional<reference> ref, node at) {
                    if (!_export_names.insert(name).second)
                        throw failure(at, "Duplicate export: " + name);
                    _out._exports.push_back({std::move(name), std::move(local), std::move(ref)});
                }

                void pattern(node n, std::vector<std::string> &names) {
                    const auto type = kind(n);
                    if (type == "identifier" || type == "shorthand_property_identifier_pattern") {
                        names.push_back(identifier(n));
                    } else if (type == "assignment_pattern" || type == "object_assignment_pattern") {
                        pattern(field(n, "left"), names);
                    } else if (type == "pair_pattern") {
                        pattern(field(n, "value"), names);
                    } else if (type == "object_pattern" || type == "array_pattern" || type == "rest_pattern") {
                        for (const auto child : children(n))
                            pattern(child, names);
                    } else {
                        throw failure(n, "Unsupported exported declaration pattern");
                    }
                }

                std::string default_value(node n) {
                    const auto name = _out._helper + "_default";
                    _bindings.insert(name);
                    add_export("default", name, {}, n);
                    const auto type = kind(n);
                    if (type == "function_expression" || type == "generator_function" ||
                        type == "function_declaration" || type == "generator_function_declaration") {
                        if (present(field(n, "name")))
                            throw failure(n, "Unexpected named default function expression");
                        const auto params = field(n, "parameters");
                        if (!present(params))
                            throw failure(n, "Malformed default function");
                        const auto prefix = raw(n).substr(0, begin(params) - begin(n));
                        _out._anonymous_default_function = true;
                        return std::string(prefix) + " " + name + body(begin(params), end(n));
                    }
                    // A property initializer gives anonymous class/arrow expressions the
                    // same inferred name as an original ES module's default expression.
                    return "const " + name + "=({default:(" + body(begin(n), end(n)) + ")}).default;";
                }

                std::string export_statement(node n) {
                    _last = n;
                    const auto decl = field(n, "declaration");
                    const auto value = field(n, "value");
                    const auto is_default = token(n, "default");
                    if (present(decl)) {
                        const auto type = kind(decl);
                        if (type == "lexical_declaration" || type == "variable_declaration") {
                            if (is_default)
                                throw failure(decl, "Default variable declaration is unsupported");
                            std::vector<std::string> names;
                            for (const auto item : children(decl))
                                if (kind(item) == "variable_declarator")
                                    pattern(field(item, "name"), names);
                            for (const auto &name : names)
                                add_export(name, name, {}, decl);
                        } else {
                            const auto binding = field(decl, "name");
                            if (!present(binding)) {
                                if (is_default)
                                    return default_value(decl);
                                throw failure(decl, "Exported declaration needs a binding");
                            }
                            const auto local = identifier(binding);
                            add_export(is_default ? "default" : local, local, {}, decl);
                        }
                        return body(begin(decl), end(decl));
                    }
                    if (present(value))
                        return default_value(value);
                    const auto source = field(n, "source");
                    const auto module = present(source) ? std::optional{dependency(source)} : std::nullopt;
                    if (const auto list = first_of(n, "export_clause"); present(list)) {
                        for (const auto spec : children(list)) {
                            const auto name = identifier(field(spec, "name"));
                            const auto alias = field(spec, "alias");
                            const auto exported = present(alias) ? identifier(alias) : name;
                            add_export(exported, module ? std::string{} : name,
                                       module ? std::optional{reference{*module, name}} : std::nullopt, spec);
                        }
                        return ";";
                    }
                    if (const auto star = first_of(n, "namespace_export"); present(star) && module) {
                        const auto names = children(star, true);
                        add_export(identifier(names.back()), {}, reference{*module, {}}, star);
                        return ";";
                    }
                    throw failure(n, "Ambiguous star exports are unsupported; use explicit named re-exports");
                }

                const build::mod &_input;
                const table &_ids;
                record _out;
                std::set<std::string> _local_imports, _export_names, _bindings;
                std::set<std::string, std::less<>> _call_names;
                std::map<std::size_t, std::size_t> _calls;
                node _last{};
        };

        std::string getter(const reference &ref) {
            auto out = "r[" + std::to_string(ref._module) + "].ns";
            if (ref._name)
                out += '[' + quote(*ref._name) + ']';
            return out;
        }

        bool exists(const std::vector<record> &records, reference ref) {
            std::set<std::pair<std::size_t, std::string>> seen;
            while (ref._name) {
                if (!seen.emplace(ref._module, *ref._name).second)
                    return false;  // Re-export cycle without an actual binding.
                const auto &module = records.at(ref._module);
                const auto exp = std::ranges::find(module._exports, *ref._name, &definition::_name);
                if (exp == module._exports.end())
                    return false;
                if (exp->_import) {
                    ref = *exp->_import;
                    continue;
                }
                const auto imp = std::ranges::find(module._imports, exp->_local, &imported::_local);
                if (imp == module._imports.end())
                    return true;
                ref = imp->_target;
            }
            return true;
        }

        std::string emit(const std::vector<record> &modules, std::size_t entry) {
            // Factories are evaluated outside this runtime's lexical scope so user globals cannot
            // accidentally refer to runtime variables. Only the per-module import scope is injected.
            std::string js =
                "(function(factories){\nvar r=[],make,g,i;\n"
                "var own=Object.defineProperty;\n"
                "var bind=function(o,n,f){own(o,n,{get:f,enumerable:true});};\n";
            for (std::size_t i = 0; i < modules.size(); ++i)
                js += "r[" + std::to_string(i) + "]={ns:Object.create(null),scope:Object.create(null),state:0};\n";
            for (std::size_t id = 0; id < modules.size(); ++id) {
                const auto &m = modules[id];
                const auto index = std::to_string(id);
                for (const auto &imp : m._imports)
                    js += "bind(r[" + index + "].scope," + quote(imp._local) + ",()=>" + getter(imp._target) + ");\n";
                for (const auto &exp : m._exports)
                    if (exp._import)
                        js += "bind(r[" + index + "].ns," + quote(exp._name) + ",()=>" + getter(*exp._import) + ");\n";
                js += "make=factories[" + index + "](r[" + index + "].scope,bind.bind(null,r[" + index +
                      "].ns));\ng=make();g.next();r[" + index + "].body=g;\n";
                if (m._anonymous_default_function)
                    js += "own(r[" + index + "].ns.default,'name',{value:'default',configurable:true});\n";
                js += "r[" + index + "].deps=[";
                for (const auto dep : m._dependencies)
                    js += std::to_string(dep) + ',';
                js += "];\n";
            }
            js +=
                "for(i=0;i<r.length;++i){Object.preventExtensions(r[i].scope);Object.preventExtensions(r[i].ns);}\n"
                "function run(i){var m=r[i];if(m.state)return;m.state=1;"
                "for(var j of m.deps)run(j);m.body.next();m.state=2;}\n";
            js += "run(" + std::to_string(entry) + ");\n})([\n";
            for (const auto &m : modules) {
                // The factory is deliberately sloppy to provide standard JS lexical import lookup via with.
                // Its returned module body is always strict and uses no eval or Function constructor.
                js += "function(" + m._helper + "_scope," + m._helper + "_bind){with(" + m._helper +
                      "_scope){return function*(){'use strict';\n";
                for (const auto &exp : m._exports)
                    if (!exp._import)
                        js += m._helper + "_bind(" + quote(exp._name) + ",()=>" + exp._local + ");\n";
                js += "yield;\n" + m._body + "\n};}},\n";
            }
            js += "]);\n";
            return js;
        }
    }  // namespace

    build::bundle_result link(const build::mod_graph &graph) {
        try {
            std::vector<const build::mod *> sorted;
            for (const auto &m : graph._mods)
                sorted.push_back(&m);
            std::ranges::sort(sorted, {}, &build::mod::_id);
            table ids;
            for (std::size_t i = 0; i < sorted.size(); ++i)
                ids.emplace(sorted[i]->_id, i);
            std::vector<record> modules;
            for (const auto *input : sorted)
                modules.push_back(module_linker(*input, ids).parse());
            for (const auto &m : modules) {
                for (const auto &imp : m._imports)
                    if (!exists(modules, imp._target))
                        return {{}, {{m._id, {}, "Imported name is not exported: " + *imp._target._name}}};
                for (const auto &exp : m._exports)
                    if (exp._import && !exists(modules, *exp._import))
                        return {{}, {{m._id, {}, "Re-exported name is not exported: " + *exp._import->_name}}};
            }
            // Tree-sitter accepts syntax trees with some ECMAScript early errors.
            // Compile the linked input graph and the actual emitted script before publishing either a
            // library result or a CLI output. No script, module initialization, or filesystem loader runs.
            js::runtime js_runtime;
            js::context js_context(js_runtime);
            js_context.check_modules(graph);
            auto script = emit(modules, ids.at(graph._entry));
            js_context.check_script(script);
            return {std::move(script), {}};
        } catch (const diagnostic_error &e) {
            return {{}, {e._value}};
        } catch (const std::exception &e) {
            return {{}, {{graph._entry, {}, e.what()}}};
        }
    }
}  // namespace elt::compiler
