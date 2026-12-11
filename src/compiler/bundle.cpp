#include <algorithm>
#include <array>
#include <cstdint>
#include <elt/build/bundle.hpp>
#include <fstream>
#include <map>
#include <set>
#include <span>

#include "link.hpp"
#include "syntax.hpp"

namespace elt::build {
    namespace {
        namespace fs = std::filesystem;
        using compiler::begin;
        using compiler::bytes;
        using compiler::end;
        using compiler::failure;
        using compiler::field;
        using compiler::kind;
        using compiler::node;
        using compiler::present;
        using compiler::quote;

#include "asset_adapter.inc"
#include "asset_color_css.inc"
#include "asset_color_picker.inc"
#include "asset_constants.inc"
#include "asset_inspect_runtime.inc"
#include "asset_inspect_source.inc"
#include "asset_inspector_styles.inc"
#include "asset_jsx_runtime.inc"
#include "asset_picker_color.inc"
#include "asset_picker_symbols.inc"
#include "asset_react.inc"
#include "asset_react_license.inc"
#include "asset_reconciler.inc"
#include "asset_reconciler_license.inc"
#include "asset_scheduler.inc"
#include "asset_scheduler_license.inc"
#include "asset_style_sheet.inc"

        constexpr std::size_t graph_limit = 4 * 1024 * 1024;
        constexpr std::size_t module_limit = 256;
        constexpr std::size_t module_size_limit = 4 * 1024 * 1024;

        std::string utf8(const fs::path &path) {
            const auto name = path.generic_u8string();
            return {reinterpret_cast<const char *>(name.data()), name.size()};
        }

        fs::path from_utf8(std::string_view name) {
            return fs::path(std::u8string(reinterpret_cast<const char8_t *>(name.data()), name.size()));
        }

        std::string extension(const fs::path &path) {
            auto value = utf8(path.extension());
            for (auto &ch : value)
                if (ch >= 'A' && ch <= 'Z')
                    ch += 'a' - 'A';
            return value;
        }

        std::string read(const fs::path &path) {
            std::ifstream file(path, std::ios::binary);
            if (!file)
                throw std::runtime_error("Cannot open input: " + utf8(path.filename()));
            std::string text(compiler::source_limit + 1, '\0');
            file.read(text.data(), static_cast<std::streamsize>(text.size()));
            const auto got = static_cast<std::size_t>(file.gcount());
            if (got > compiler::source_limit || (!file.eof() && file.fail()))
                throw std::runtime_error("Input is unreadable or exceeds 1 MiB");
            text.resize(got);
            if (text.starts_with("\xef\xbb\xbf"))
                text.erase(0, 3);
            if (text.find('\0') != std::string::npos)
                throw std::runtime_error("Input contains a NUL byte");
            return text;
        }

        bool legal_id(std::string_view id) {
            return id.starts_with("elt:") && id.size() > 4 && id.size() <= 1024 &&
                   std::ranges::none_of(id, [](unsigned char ch) {
                       return ch < 32 || ch == 127 || ch == '\\';
                   });
        }

        struct asset {
                std::string_view _name;
                std::span<const std::string_view> _fragments;
                bool _commonjs{};
                bool _css{};
        };

        constexpr asset assets[] = {
            {"elt:vendor/react", asset_react, true},
            {"elt:vendor/jsx-runtime", asset_jsx_runtime, true},
            {"elt:vendor/react-reconciler", asset_reconciler, true},
            {"elt:vendor/reconciler-constants", asset_constants, true},
            {"elt:vendor/scheduler", asset_scheduler, true},
            {"elt:renderer/react_adapter.js", asset_adapter},
            {"elt:renderer/inspect_jsx_runtime.js", asset_inspect_runtime},
            {"elt:renderer/inspect_source.js", asset_inspect_source},
            {"elt:renderer/inspector_styles.js", asset_inspector_styles},
            {"elt:renderer/style_sheet.js", asset_style_sheet},
            {"elt:renderer/components/color-picker.jsx", asset_color_picker},
            {"elt:renderer/components/color-picker.css", asset_color_css, false, true},
            {"elt:renderer/components/picker-color.js", asset_picker_color},
            {"elt:renderer/components/picker-symbols.js", asset_picker_symbols},
        };

        struct alias {
                std::string_view _import;
                std::string_view _module;
        };

        constexpr alias aliases[] = {
            {"react", "elt:vendor/react"},
            {"react/jsx-runtime", "elt:vendor/jsx-runtime"},
            {"react/jsx-dev-runtime", "elt:renderer/inspect_jsx_runtime.js"},
            {"react-reconciler", "elt:vendor/react-reconciler"},
            {"react-reconciler/constants", "elt:vendor/reconciler-constants"},
            {"react-reconciler/constants.js", "elt:vendor/reconciler-constants"},
            {"scheduler", "elt:vendor/scheduler"},
            {"elate/react", "elt:renderer/react_adapter.js"},
            {"elate/react/color-picker", "elt:renderer/components/color-picker.jsx"},
            {"elt:jsx-runtime", "elt:renderer/inspect_jsx_runtime.js"},
            {"elt:source", "elt:renderer/inspect_source.js"},
        };

        const asset *find_asset(std::string_view id) {
            for (const auto &a : assets)
                if (a._name == id)
                    return &a;
            return nullptr;
        }

        std::string_view find_alias(std::string_view specifier) {
            for (const auto &a : aliases)
                if (a._import == specifier)
                    return a._module;
            return {};
        }

        bool supported(std::string_view extension) {
            return extension == ".js" || extension == ".mjs" || extension == ".jsx" || extension == ".css";
        }

        std::string decode_specifier(std::string_view raw, node n) {
            // Restrict specifiers to ordinary string literals; escapes can disguise paths.
            if (raw.size() <= 2 || raw.back() != raw.front() || (raw.front() != '"' && raw.front() != '\'') ||
                raw.find('\\') != std::string_view::npos || std::ranges::any_of(raw, [](unsigned char ch) {
                    return ch < 32 || ch == 127;
                }))
                throw failure(n, "Module specifier must be a nonempty unescaped string");
            return std::string(raw.substr(1, raw.size() - 2));
        }

        std::string wrap_vendor(std::string_view id, std::string_view source) {
            std::span<const std::string_view> license = asset_react_license;
            if (id == "elt:vendor/react-reconciler" || id == "elt:vendor/reconciler-constants")
                license = asset_reconciler_license;
            else if (id == "elt:vendor/scheduler")
                license = asset_scheduler_license;
            std::string out{"/*\n"};
            for (const auto part : license)
                out += part;
            out += "\n*/\n";
            if (id == "elt:vendor/jsx-runtime" || id == "elt:vendor/react-reconciler")
                out += "import __react from 'react';\n";
            if (id == "elt:vendor/react-reconciler")
                out += "import __scheduler from 'scheduler';\n";
            out += "const __module={exports:{}};\n(function(module,exports,require){\n";
            out += source;
            out += "\n})(__module,__module.exports,function(name){";
            if (id == "elt:vendor/jsx-runtime" || id == "elt:vendor/react-reconciler")
                out += "if(name==='react')return __react;";
            if (id == "elt:vendor/react-reconciler")
                out += "if(name==='scheduler')return __scheduler;";
            out +=
                "throw Error('Unsupported require in pinned React runtime: '+name);});\n"
                "export default __module.exports;\n";
            // Published production artifacts use line-start exports.name assignments.
            // This intentionally is not a CommonJS loader for user modules.
            std::set<std::string_view> exports;
            auto remaining = source;
            while (!remaining.empty()) {
                const auto line_end = remaining.find('\n');
                auto line = remaining.substr(0, line_end);
                const auto first = line.find_first_not_of(" \t");
                if (first != std::string_view::npos)
                    line.remove_prefix(first);
                if (line.starts_with("exports.")) {
                    constexpr std::string_view identifier =
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_$";
                    auto name = line.substr(8);
                    name = name.substr(0, name.find_first_not_of(identifier));
                    if (!name.empty() && name != "default")
                        exports.insert(name);
                }
                if (line_end == std::string_view::npos)
                    break;
                remaining.remove_prefix(line_end + 1);
            }
            if (!exports.empty()) {
                out += "export const {";
                for (const auto name : exports) {
                    out += name;
                    out += ',';
                }
                out += "}=__module.exports;\n";
            }
            return out;
        }

        class project {
            public:
                explicit project(proj_result &result) : _result(result) {}

                void load(const fs::path &entry, const fs::path &root) {
                    const auto absolute = fs::absolute(entry).lexically_normal();
                    _root_input = (root.empty() ? absolute.parent_path() : fs::absolute(root)).lexically_normal();
                    _root = fs::weakly_canonical(_root_input);
                    if (extension(absolute) == ".css" || !supported(extension(absolute)))
                        throw std::runtime_error("Expected a .jsx, .js, or .mjs entry");
                    _result._graph._entry = load_path(absolute);
                }

            private:
                static std::optional<fs::path> relative(const fs::path &path, const fs::path &root) {
                    auto rel = path.lexically_relative(root);
                    if (rel.empty() || rel.is_absolute() || *rel.begin() == "..")
                        return std::nullopt;
                    return rel;
                }

                bool enter(const std::string &id) {
                    if (!legal_id(id))
                        throw std::runtime_error("Invalid or excessively long module path");
                    if (_visited.contains(id))
                        return false;
                    if (_visited.size() >= module_limit)
                        throw std::runtime_error("Module graph exceeds 256 modules");
                    _visited.insert(id);
                    return true;
                }

                void add(std::string id, std::string source) {
                    if (_bytes + source.size() > graph_limit || source.size() > module_size_limit)
                        throw std::runtime_error("Module graph exceeds 4 MiB");
                    _bytes += source.size();
                    _result._graph._mods.push_back({std::move(id), std::move(source)});
                }

                void watch(const fs::path &path) {
                    if (std::ranges::find(_result._inputs, path) == _result._inputs.end())
                        _result._inputs.push_back(path);
                }

                std::string load_path(const fs::path &path) {
                    const auto lexical = path.lexically_normal();
                    if (!relative(lexical, _root_input) && !relative(lexical, _root))
                        throw std::runtime_error("Import escapes the project root");
                    watch(path);
                    const auto canonical = fs::weakly_canonical(path);
                    const auto rel = relative(canonical, _root);
                    if (!rel)
                        throw std::runtime_error("Import symlink escapes the project root");
                    watch(canonical);
                    const auto name = utf8(*rel);
                    auto id = "elt:project/" + name;
                    if (!enter(id))
                        return id;
                    if (!fs::is_regular_file(canonical))
                        throw std::runtime_error("Module not found: " + name);
                    std::string original;
                    try {
                        original = read(canonical);
                        const auto dir = canonical.parent_path();
                        if (extension(canonical) == ".css") {
                            add(id, rewrite(css(original, name), dir, {}));
                        } else {
                            resolved_imports links;
                            const compiler::syntax parsed(original);
                            for (const auto n : imports(parsed.root()))
                                resolve_at(original, n, dir, {}, links);
                            auto source = transform_source(original, name);
                            add(id, rewrite(source, dir, {}, std::move(links)));
                        }
                    } catch (const failure &e) {
                        _result._errs.push_back({name, compiler::utf16_column(original, e._pos, e._offset), e.what()});
                    } catch (const std::exception &e) {
                        _result._errs.push_back({name, {}, e.what()});
                    }
                    return id;
                }

                static std::string css(std::string_view source, std::string_view name) {
                    return "import {registerStyleSource} from 'elate/react';const text=" + quote(source) +
                           ";export default registerStyleSource(text," + quote(name) + ");\n";
                }

                std::string transform_source(std::string_view source, std::string_view name) {
                    auto converted = jsx::xform(source, name);
                    if (!converted) {
                        _result._errs.insert(_result._errs.end(), converted._errs.begin(), converted._errs.end());
                        return {};
                    }
                    return std::move(converted._js);
                }

                std::string load_asset(std::string_view id) {
                    const auto a = find_asset(id);
                    if (!a)
                        throw std::runtime_error("Missing embedded renderer input");
                    auto name = std::string(id);
                    if (!enter(name))
                        return name;
                    std::string source;
                    for (const auto part : a->_fragments)
                        source += part;
                    if (a->_commonjs)
                        source = wrap_vendor(id, source);
                    else if (a->_css)
                        source = css(source, id.substr(4));
                    else if (id.ends_with(".jsx"))
                        source = transform_source(source, id.substr(4));
                    const auto dir = from_utf8(id.substr(4)).parent_path();
                    add(name, rewrite(source, {}, dir));
                    return name;
                }

                std::string resolve(const std::string &specifier, const fs::path &dir, const fs::path &virtual_dir) {
                    if (const auto embedded = find_alias(specifier); !embedded.empty())
                        return load_asset(embedded);
                    if (!specifier.starts_with("./") && !specifier.starts_with("../"))
                        throw std::runtime_error("Unsupported import " + specifier +
                                                 " (expected a local file or Elate/React)");
                    auto relative_path = from_utf8(specifier);
                    if (!virtual_dir.empty()) {
                        const auto id = "elt:" + utf8((virtual_dir / relative_path).lexically_normal());
                        return load_asset(id);
                    }
                    const auto path = (dir / relative_path).lexically_normal();
                    if (!relative(path, _root))
                        throw std::runtime_error("Import escapes the project root: " + specifier);
                    if (path.has_extension()) {
                        if (!supported(extension(path)))
                            throw std::runtime_error("Unsupported module extension: " + specifier);
                        return load_path(path);
                    }
                    std::vector<fs::path> candidates;
                    for (const auto ext : {".js", ".jsx", ".mjs", ".css"}) {
                        auto expanded = path;
                        expanded += ext;
                        candidates.push_back(std::move(expanded));
                    }
                    for (const auto index : {"index.js", "index.jsx", "index.mjs"})
                        candidates.push_back(path / index);
                    std::optional<fs::path> first;
                    for (const auto &candidate : candidates) {
                        watch(candidate);
                        if (!first && fs::is_regular_file(candidate))
                            first = candidate;
                    }
                    if (!first)
                        throw std::runtime_error("Cannot resolve module " + specifier);
                    return load_path(*first);
                }

                using resolved_imports = std::map<std::string, std::string, std::less<>>;

                static std::vector<node> imports(node root) {
                    std::vector<node> pending{root};
                    std::vector<node> paths;
                    while (!pending.empty()) {
                        const auto n = pending.back();
                        pending.pop_back();
                        const auto t = kind(n);
                        if (t == "import_statement" || t == "export_statement") {
                            if (const auto path = field(n, "source"); present(path))
                                paths.push_back(path);
                        } else if (t == "call_expression") {
                            const auto fn = field(n, "function");
                            if (present(fn) && kind(fn) == "import")
                                throw failure(n, "Dynamic import is not supported; use a static import");
                        }
                        for (auto i = ts_node_named_child_count(n); i > 0; --i)
                            pending.push_back(ts_node_named_child(n, i - 1));
                    }
                    std::ranges::sort(paths, {}, compiler::begin);
                    return paths;
                }

                std::string_view resolve_at(std::string_view source, node n, const fs::path &dir,
                                            const fs::path &virtual_dir, resolved_imports &links) {
                    const auto specifier = decode_specifier(bytes(source, n), n);
                    if (const auto found = links.find(specifier); found != links.end())
                        return found->second;
                    try {
                        return links.emplace(specifier, resolve(specifier, dir, virtual_dir)).first->second;
                    } catch (const std::exception &e) {
                        throw failure(n, e.what());
                    }
                }

                std::string rewrite(std::string_view source, const fs::path &dir, const fs::path &virtual_dir,
                                    resolved_imports links = {}) {
                    const compiler::syntax parsed(source, module_size_limit);
                    std::size_t offset{};
                    std::string out;
                    for (const auto n : imports(parsed.root())) {
                        out += source.substr(offset, begin(n) - offset);
                        out += quote(resolve_at(source, n, dir, virtual_dir, links));
                        offset = end(n);
                    }
                    out += source.substr(offset);
                    return out;
                }

                proj_result &_result;
                fs::path _root, _root_input;
                std::set<std::string, std::less<>> _visited;
                std::size_t _bytes{};
        };

    }  // namespace

    proj_result load_proj(const fs::path &entry, const fs::path &root) {
        proj_result result;
        try {
            project(result).load(entry, root);
        } catch (const std::exception &e) {
            result._errs.push_back({utf8(entry.filename()), {}, e.what()});
        }
        if (!result)
            result._graph = {};
        return result;
    }

    bundle_result bundle(const fs::path &entry, const fs::path &root) {
        auto project = load_proj(entry, root);
        if (!project)
            return {{}, std::move(project._errs)};
        return bundle(project._graph);
    }

    bundle_result bundle(const mod_graph &graph) {
        const auto invalid = [] {
            return bundle_result{{}, {{"", {}, "Invalid Elate module graph"}}};
        };
        if (!legal_id(graph._entry) || graph._mods.empty() || graph._mods.size() > module_limit)
            return invalid();
        std::set<std::string_view> ids;
        std::size_t bytes{};
        for (const auto &value : graph._mods) {
            if (!legal_id(value._id) || !ids.insert(value._id).second || value._src.size() > module_size_limit ||
                value._src.find('\0') != std::string::npos || value._src.size() > graph_limit - bytes)
                return invalid();
            bytes += value._src.size();
        }
        if (!ids.contains(graph._entry))
            return invalid();
        return compiler::link(graph);
    }
}  // namespace elt::build
