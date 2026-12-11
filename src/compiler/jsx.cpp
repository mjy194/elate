#include <algorithm>
#include <charconv>
#include <cstdint>
#include <elt/jsx/transform.hpp>
#include <utility>

#include "syntax.hpp"

namespace elt::compiler {
    std::string quote(std::string_view value) {
        constexpr std::string_view hex = "0123456789abcdef";
        std::string result{"\""};
        for (std::size_t i = 0; i < value.size(); ++i) {
            const auto ch = static_cast<unsigned char>(value[i]);
            if (ch == '"' || ch == '\\') {
                result += '\\';
                result += static_cast<char>(ch);
            } else if (ch < 32) {
                result += "\\u00";
                result += hex[ch >> 4];
                result += hex[ch & 15];
            } else if (value.substr(i, 3) == "\xE2\x80\xA8" || value.substr(i, 3) == "\xE2\x80\xA9") {
                result += value[i + 2] == static_cast<char>(0xA8) ? "\\u2028" : "\\u2029";
                i += 2;
            } else {
                result += static_cast<char>(ch);
            }
        }
        result += '"';
        return result;
    }

    namespace {
        bool element(node n) {
            return kind(n) == "jsx_element" || kind(n) == "jsx_self_closing_element";
        }

        bool text(node n) {
            return kind(n) == "jsx_text" || kind(n) == "html_character_reference";
        }

        void utf8(std::string &out, std::uint32_t cp) {
            if (cp < 0x80) {
                out += static_cast<char>(cp);
                return;
            }
            const auto append = [&](unsigned ch) {
                out += static_cast<char>(ch);
            };
            if (cp < 0x800) {
                append(0xc0 | (cp >> 6));
            } else if (cp < 0x10000) {
                append(0xe0 | (cp >> 12));
                append(0x80 | ((cp >> 6) & 63));
            } else {
                append(0xf0 | (cp >> 18));
                append(0x80 | ((cp >> 12) & 63));
                append(0x80 | ((cp >> 6) & 63));
            }
            append(0x80 | (cp & 63));
        }

        std::string entities(std::string_view in, node where) {
            std::string out;
            while (!in.empty()) {
                const auto i = in.find('&');
                if (i == std::string_view::npos) {
                    out += in;
                    break;
                }
                out += in.substr(0, i);
                in.remove_prefix(i);
                const auto j = in.find(';');
                const auto name = j == std::string_view::npos ? std::string_view{} : in.substr(1, j - 1);
                bool recognized = !name.empty() && name.size() <= 30;
                for (const auto ch : name)
                    recognized = recognized && ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                                                (ch >= '0' && ch <= '9') || ch == '#');
                if (!recognized) {
                    out += '&';
                    in.remove_prefix(1);
                    continue;
                }
                std::uint32_t cp{};
                if (name == "amp")
                    cp = '&';
                else if (name == "apos")
                    cp = '\'';
                else if (name == "quot")
                    cp = '"';
                else if (name == "lt")
                    cp = '<';
                else if (name == "gt")
                    cp = '>';
                else if (name == "nbsp")
                    cp = 160;
                else if (name.front() == '#') {
                    auto digits = name.substr(1);
                    int base = 10;
                    if (!digits.empty() && (digits.front() == 'x' || digits.front() == 'X')) {
                        base = 16;
                        digits.remove_prefix(1);
                    }
                    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), cp, base);
                    if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || !cp ||
                        cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
                        throw failure(where, "Invalid numeric JSX entity");
                } else {
                    throw failure(where, "Unsupported JSX entity &" + std::string(name) + ";");
                }
                utf8(out, cp);
                in.remove_prefix(j + 1);
            }
            return out;
        }

        std::string trim_lines(std::string string) {
            std::replace(string.begin(), string.end(), '\t', ' ');
            std::string out;
            std::string_view lines = string;
            bool first = true;
            while (true) {
                const auto newline = lines.find_first_of("\r\n");
                const auto last = newline == std::string_view::npos;
                auto line = lines.substr(0, newline);
                if (!first) {
                    const auto start = line.find_first_not_of(' ');
                    line = start == std::string_view::npos ? std::string_view{} : line.substr(start);
                }
                if (!last) {
                    const auto stop = line.find_last_not_of(' ');
                    line = stop == std::string_view::npos ? std::string_view{} : line.substr(0, stop + 1);
                }
                if (!line.empty()) {
                    if (!out.empty() && !first)
                        out += ' ';
                    out += line;
                }
                if (last)
                    return out;
                lines.remove_prefix(newline + (lines.substr(newline, 2) == "\r\n" ? 2 : 1));
                first = false;
            }
        }

        class rewrite {
            public:
                rewrite(std::string_view source, std::string_view file, jsx::xform_result &result)
                    : _src(source), _file(file), _result(result) {
                    _jsx_name = "__elt_jsx";
                    while (_src.find(_jsx_name) != std::string_view::npos)
                        _jsx_name += '_';
                    _fragment = _jsx_name + "_fragment";
                    _register = _jsx_name + "_register";
                }

                std::string run(node program) {
                    const auto components = std::string(_src.substr(0, begin(program))) + convert(program) +
                                            std::string(_src.substr(end(program)));
                    if (_result._elems.empty())
                        return components;
                    std::string prefix = "import {jsxDEV as " + _jsx_name + ",Fragment as " + _fragment +
                                         "} from 'elt:jsx-runtime';import {registerSource as " + _register +
                                         "} from 'elt:source';\n";
                    // Modules evaluate their dependencies first; imports are still hoisted.
                    prefix += _register + "(" + quote(_file) + "," + quote(_src) + ");\n";
                    if (components.starts_with("#!")) {
                        const auto line = components.find('\n');
                        if (line != std::string::npos)
                            return components.substr(0, line + 1) + prefix + components.substr(line + 1);
                    }
                    return prefix + components;
                }

            private:
                std::string raw(node n) const {
                    return std::string(bytes(_src, n));
                }

                std::string convert(node n) {
                    if (element(n))
                        return convert_element(n);
                    std::string out;
                    std::size_t offset = begin(n);
                    for (unsigned i = 0; i < ts_node_named_child_count(n); ++i) {
                        const auto ch = ts_node_named_child(n, i);
                        out += _src.substr(offset, begin(ch) - offset);
                        out += convert(ch);
                        offset = end(ch);
                    }
                    out += _src.substr(offset, end(n) - offset);
                    return out;
                }

                node expression(node n) const {
                    for (unsigned i = 0; i < ts_node_named_child_count(n); ++i) {
                        const auto ch = ts_node_named_child(n, i);
                        if (!ts_node_is_extra(ch))
                            return ch;
                    }
                    return {};
                }

                std::string convert_element(node n) {
                    const auto location = source_position(_src, n);
                    _result._elems.push_back(location);
                    const auto self = kind(n) == "jsx_self_closing_element";
                    const auto opening = self ? n : field(n, "open_tag");
                    const auto name = field(opening, "name");
                    const auto tag = present(name) ? raw(name) : std::string{};
                    if (!self) {
                        const auto closing = field(field(n, "close_tag"), "name");
                        if (tag != (present(closing) ? raw(closing) : std::string{}))
                            throw failure(field(n, "close_tag"), "JSX closing tag does not match " + tag);
                    }
                    if (present(name) && kind(name) == "jsx_namespace_name")
                        throw failure(name, "JSX namespace tags are unsupported");
                    std::string target = _fragment;
                    if (!tag.empty()) {
                        const auto intrinsic = kind(name) == "identifier" &&
                                               ((tag[0] >= 'a' && tag[0] <= 'z') || tag.find('-') != std::string::npos);
                        target = intrinsic ? quote(tag) : tag;
                    }

                    std::string props;
                    for (unsigned i = 0; i < ts_node_named_child_count(opening); ++i) {
                        const auto attr = ts_node_named_child(opening, i);
                        if (kind(attr) == "jsx_expression") {
                            const auto expr = expression(attr);
                            if (!present(expr) || kind(expr) != "spread_element")
                                throw failure(attr, "Expected a JSX spread attribute");
                            props += "..." + std::string("(") + convert(expression(expr)) + "),";
                        } else if (kind(attr) == "jsx_attribute") {
                            const auto attr_name = ts_node_named_child(attr, 0);
                            if (kind(attr_name) == "jsx_namespace_name")
                                throw failure(attr_name, "JSX namespace attributes are unsupported");
                            const auto value = ts_node_named_child(attr, 1);
                            // Computed keys keep __proto__ as an ordinary own property.
                            props += "[" + quote(raw(attr_name)) + "]:";
                            if (!present(value)) {
                                props += "true";
                            } else if (kind(value) == "string") {
                                auto val = raw(value);
                                props += quote(entities(std::string_view(val).substr(1, val.size() - 2), value));
                            } else if (kind(value) == "jsx_expression") {
                                const auto expr = expression(value);
                                if (!present(expr) || kind(expr) == "spread_element")
                                    throw failure(value, "Expected a JSX attribute expression");
                                props += "(" + convert(expr) + ")";
                            } else {
                                props += convert_element(value);
                            }
                            props += ',';
                        }
                    }

                    std::vector<std::string> children;
                    for (unsigned i = 0, count = self ? 0 : ts_node_named_child_count(n); i < count; ++i) {
                        auto ch = ts_node_named_child(n, i);
                        if (text(ch)) {
                            const auto start = begin(ch);
                            auto stop = end(ch);
                            while (i + 1 < count && text(ts_node_named_child(n, i + 1))) {
                                ch = ts_node_named_child(n, ++i);
                                stop = end(ch);
                            }
                            // Whitespace is normalized before character references are decoded.
                            const auto joined = entities(trim_lines(std::string(_src.substr(start, stop - start))), ch);
                            if (!joined.empty())
                                children.push_back(quote(joined));
                        } else if (element(ch)) {
                            children.push_back(convert_element(ch));
                        } else if (kind(ch) == "jsx_expression") {
                            const auto expr = expression(ch);
                            if (!present(expr))
                                continue;
                            if (kind(expr) == "spread_element")
                                throw failure(ch, "Spread children are unsupported");
                            children.push_back("(" + convert(expr) + ")");
                        }
                    }

                    if (!children.empty()) {
                        props += "children:";
                        if (children.size() == 1) {
                            props += children.front();
                        } else {
                            props += '[';
                            for (const auto &child : children)
                                props += child + ',';
                            props += ']';
                        }
                    }

                    return _jsx_name + "(" + target + ",{" + props + "},void 0," +
                           (children.size() > 1 ? "true" : "false") + ",{fileName:" + quote(_file) +
                           ",lineNumber:" + std::to_string(location._line) +
                           ",columnNumber:" + std::to_string(location._col) + "})";
                }

                std::string_view _src;
                std::string_view _file;
                jsx::xform_result &_result;
                std::string _jsx_name, _fragment, _register;
        };
    }  // namespace
}  // namespace elt::compiler

elt::jsx::xform_result elt::jsx::xform(std::string_view source, std::string_view filename) {
    xform_result result;
    try {
        const compiler::syntax syntax(source);
        result._js = compiler::rewrite(source, filename, result).run(syntax.root());
    } catch (const compiler::failure &e) {
        result._errs.push_back({std::string(filename), compiler::utf16_column(source, e._pos, e._offset), e.what()});
        result._elems.clear();
    } catch (const std::exception &e) {
        result._errs.push_back({std::string(filename), {}, e.what()});
        result._elems.clear();
    }
    return result;
}
