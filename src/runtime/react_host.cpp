#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl/slider.hpp>
#include <elt/ui/style/css_value.hpp>
#include <elt/ui/style/style_engine.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "js/engine.hpp"

namespace elt::runtime {
    using namespace core;

    namespace {
        core::prop_value spacing_value(insets edges) {
            if (edges == insets::uniform(edges._top))
                return edges._top;
            return edges;
        }
    }  // namespace

    struct react_host::impl {
            using clock = std::chrono::steady_clock;

            struct timer {
                    clock::time_point _due;
                    js::value _callback;
            };

            struct builtin_registry {
                    core::type_registry _registry;

                    builtin_registry() {
                        ui::register_builtin_ctrls(_registry);
                    }
            };

            struct handle {
                    std::weak_ptr<ctrl> _control;
                    std::unique_ptr<handle> &_queue;
                    std::unique_ptr<handle> _next{};

                    static void finalize(std::unique_ptr<handle> dead) noexcept {
                        auto &queue = dead->_queue;
                        dead->_next = std::move(queue);
                        queue = std::move(dead);
                    }
            };

            struct reclaim_queue {
                    std::unique_ptr<handle> _head;

                    std::unique_ptr<handle> pop() noexcept {
                        auto item = std::move(_head);
                        if (item)
                            _head = std::move(item->_next);
                        return item;
                    }

                    ~reclaim_queue() {
                        while (pop()) {}
                    }
            };

            // The queue outlives the runtime: dropping pending jobs during runtime
            // teardown can still finalize a wrapper. The queue only destroys handles
            // on shutdown; tree mutation is done by reclaim_candidates at safe points.
            reclaim_queue _reclaim;
            js::runtime _runtime;
            js::context _ctx{_runtime};
            js::native_class<handle> _handle_class{_runtime, "ElateControl"};
            builtin_registry _types;
            core::uitree _uitree{_types._registry};
            node_id _root = _uitree.create(*_types._registry.find("view"));
            ui::ctrl_scene _controls{_uitree, _root};
            ui::input_router _input{_controls};
            std::map<int, timer> _timers;
            std::set<std::pair<clock::time_point, int>> _schedule;
            int _timer_id = 0;
            std::string _reported_error;
            std::string _window_title{"Elate"};
            ui::wnd_decor _window_decor{ui::wnd_decor::custom};
            elt::szf _window_client_sz{640, 480};
            float _window_ui_scale{1.0f};
            std::function<void(std::string_view)> _on_window_title;
            std::function<void(float)> _on_ui_scale;
            bool _window_sealed = false;
            const clock::time_point _start = clock::now();

            enum bridge_op {
                create,
                move,
                remove,
                text,
                enabled,
                now,
                timeout,
                cancel,
                report,
                configure_window,
                set_ui_scale,
                set_prop,
                set_props,
                legacy_style,
                load_style_sheet,
                replace_style_sheets,
                clear_style_sheets,
                apply_node_style,
                is_attached,
                on_click,
                on_key_down,
                on_change,
                slider_value,
                begin_commit,
                end_commit,
                inspect_source,
                inspect_begin,
                inspect_row,
                inspect_end,
                mark_tool,
                post_message,
                receive_message
            };

            std::function<void(std::string_view)> _on_message;
            std::optional<js::value> _receive_message;
            bool _committing{};
            bool _inspecting{}, _has_inspection_tree{};
            std::uint64_t _inspection_revision{};
            std::vector<react_inspect_node> _inspection_tree;
            std::vector<react_window_record> _window_records;
            std::vector<react_inspect_node> _inspection_draft;
            std::set<int> _inspection_ids;
            std::vector<react_source_file> _sources;
            std::size_t _source_bytes{};

            // Treat bundle metadata as untrusted data even though the JS itself is running locally.
            int register_source(std::string path, std::string text) {
                if (path.empty() || path.size() > 240 || path.ends_with('/') || text.size() > 256U * 1024U ||
                    text.find('\0') != text.npos || _sources.size() >= 128 ||
                    _source_bytes + text.size() > 4U * 1024U * 1024U)
                    return 0;
                for (const auto ch : path)
                    if (static_cast<unsigned char>(ch) < 32 || ch == 127 || ch == ':' || ch == '\\')
                        return 0;
                for (auto rest = std::string_view{path}; !rest.empty();) {
                    const auto slash = rest.find('/');
                    const auto part = rest.substr(0, slash);
                    if (part.empty() || part.front() == '.' || part == "node_modules")
                        return 0;
                    if (slash == rest.npos)
                        break;
                    rest.remove_prefix(slash + 1);
                }
                for (std::size_t i = 0; i < _sources.size(); ++i)
                    if (_sources[i]._path == path)
                        return _sources[i]._text == text ? static_cast<int>(i + 1) : 0;
                react_source_file file{std::move(path), std::move(text), {0}};
                const auto contents = std::string_view{file._text};
                for (std::size_t i = 0; i < contents.size(); ++i) {
                    if (contents[i] == '\r') {
                        if (i + 1 < contents.size() && contents[i + 1] == '\n')
                            ++i;
                    } else if (contents.substr(i).starts_with("\xe2\x80\xa8") ||
                               contents.substr(i).starts_with("\xe2\x80\xa9")) {
                        i += 2;
                    } else if (contents[i] != '\n')
                        continue;
                    if (file._starts.size() >= 32768U)
                        return 0;
                    file._starts.push_back(static_cast<std::uint32_t>(i + 1));
                }
                _source_bytes += file._text.size();
                _sources.push_back(std::move(file));
                return static_cast<int>(_sources.size());
            }

            struct live_prop {
                    prop_value _declared;
                    bool _modified{};
                    bool _authored{};
            };

            using live_props = std::map<std::string, live_prop, std::less<>>;
            std::map<node_id, live_props> _live_props;

            std::map<node_id, std::string> _tool_tags;
            ui::style::style_engine _style_engine;
            std::map<node_id, std::string> _native_traces;

            void enable_inspection() {
                if (_inspecting)
                    return;
                const auto global = _ctx.global();
                auto bridge = _ctx.object();
                register_fn(bridge.view(), "begin", 0, inspect_begin);
                register_fn(bridge.view(), "source", 2, inspect_source);
                register_fn(bridge.view(), "row", 8, inspect_row);
                register_fn(bridge.view(), "end", 0, inspect_end);
                _ctx.set(global.view(), "__elateInspector", std::move(bridge));
                _inspecting = true;
            }

            bool apply_property(node_id id, std::string_view name, const prop_value &value, bool authored = true) {
                if (!authored) {
                    const auto *prop = _types._registry.find_prop(_uitree.type_of(id), name);
                    if (prop && prop->_unset) {
                        auto *object = _uitree.control(id);
                        if (!object)
                            return false;
                        prop->_unset(*object);
                        return true;
                    }
                }
                if (name != "enabled")
                    return _uitree.set_prop(id, name, value);
                const auto *flag = std::get_if<bool>(&value);
                return flag && _uitree.set_enabled(id, *flag);
            }

            bool apply_declared(node_id id, std::string_view name, const prop_value &value, bool theme_refresh = false,
                                bool authored = true) {
                if (!_inspecting)
                    return apply_property(id, name, value, authored);
                auto *prop = find_live_prop(id, name);
                if (prop && prop->_declared == value && prop->_authored == authored)
                    return prop->_modified || apply_property(id, name, value, authored);
                if (theme_refresh && prop && prop->_modified) {
                    // Re-resolution changes what Reset restores, not the active Inspector override.
                    prop->_declared = value;
                    prop->_authored = authored;
                } else {
                    if (!apply_property(id, name, value, authored))
                        return false;
                    _live_props[id].insert_or_assign(std::string(name), live_prop{value, false, authored});
                }
                ++_inspection_revision;
                return true;
            }

            live_prop *find_live_prop(node_id id, std::string_view name) {
                const auto node = _live_props.find(id);
                if (node == _live_props.end())
                    return nullptr;
                const auto prop = node->second.find(name);
                return prop == node->second.end() ? nullptr : &prop->second;
            }

            static bool is_spacing_edge_prop(std::string_view name) {
                constexpr std::string_view edges[]{"paddingTop", "paddingRight", "paddingBottom", "paddingLeft",
                                                   "marginTop",  "marginRight",  "marginBottom",  "marginLeft"};
                return std::find(std::begin(edges), std::end(edges), name) != std::end(edges);
            }

            std::vector<ui::style::authored_decl> parse_authored_bag(node_id id, js::value_view bag,
                                                                     bool allow_layout) {
                std::vector<ui::style::authored_decl> result;
                if (_ctx.is_undefined(bag) || _ctx.is_null(bag))
                    return result;
                if (!_ctx.is_object(bag))
                    throw std::invalid_argument("style requires an object");
                const auto type = _uitree.type_of(id);
                const auto props = _ctx.own_properties(bag);
                result.reserve(props.size());
                for (std::size_t i = 0; i < props.size(); ++i) {
                    auto name = props.name(i);
                    const auto raw_val = props.get(bag, i);
                    if (_ctx.is_undefined(raw_val.view()) || _ctx.is_null(raw_val.view()))
                        continue;
                    if (is_spacing_edge_prop(name)) {
                        const auto raw_str = _ctx.to_string(raw_val.view());
                        const auto edges = parse_spacing(raw_str);
                        if (!edges || *edges != insets::uniform(edges->_top))
                            throw std::invalid_argument("spacing edge requires one nonnegative integer length");
                        result.push_back({std::move(name), raw_str, edges->_top});
                        continue;
                    }
                    const auto *prop = _types._registry.find_prop(type, name);
                    if (!prop ||
                        (!prop->_style && !(allow_layout && (name == "padding" || name == "gap" || name == "columns"))))
                        throw std::invalid_argument("unsupported Elate style: " + name);
                    auto raw_str = _ctx.to_string(raw_val.view());
                    if (name == "textAlign") {
                        if (raw_str != "left" && raw_str != "center" && raw_str != "right")
                            throw std::invalid_argument("textAlign must be left, center or right");
                        const int align = raw_str == "left" ? 0 : raw_str == "center" ? 1 : 2;
                        result.push_back({std::move(name), std::move(raw_str), align});
                    } else {
                        auto value = convert_prop(*prop, raw_val.view());
                        result.push_back({std::move(name), std::move(raw_str), std::move(value)});
                    }
                }
                return result;
            }

            void apply_resolved_node_style(node_id id, bool theme_refresh) {
                const auto *descriptor = _types._registry.get(_uitree.type_of(id));
                if (!_uitree.inspect(id) || !descriptor)
                    throw std::invalid_argument("stale or foreign Elate control");
                const bool with_trace = _inspecting && _uitree.attached(_root, id);
                const auto resolved = _style_engine.resolve(id, with_trace);
                const auto kind = _uitree.type_name(id);
                const bool layout_node = kind == "column" || kind == "row" || kind == "grid";
                if (layout_node) {
                    for (const auto *name : {"padding", "gap", "columns"}) {
                        if (std::string_view(name) == "columns" && kind != "grid")
                            continue;
                        const auto *prop = _types._registry.find_prop(_uitree.type_of(id), name);
                        if (!prop || !prop->_default)
                            continue;
                        const auto it = resolved._values.find(name);
                        const auto &val = it == resolved._values.end() ? *prop->_default : it->second;
                        if (!apply_declared(id, name, val, theme_refresh, it != resolved._values.end()))
                            throw std::invalid_argument("invalid Elate layout style");
                    }
                }
                for (const auto &prop : descriptor->_props) {
                    if (!prop._style)
                        continue;
                    const auto it = resolved._values.find(prop._name);
                    const auto &val = it == resolved._values.end() ? *prop._default : it->second;
                    if (!apply_declared(id, prop._name, val, theme_refresh, it != resolved._values.end()))
                        throw std::invalid_argument("invalid Elate style");
                }
                if (with_trace) {
                    const auto it = _native_traces.find(id);
                    if (it == _native_traces.end() || it->second != resolved._trace_json) {
                        _native_traces.insert_or_assign(id, resolved._trace_json);
                        ++_inspection_revision;
                    }
                }
            }

            void apply_style_state(node_id id, bool theme_refresh) {
                if (_style_engine.has_node(id))
                    apply_resolved_node_style(id, theme_refresh);
                else {
                    _native_traces.erase(id);
                    ++_inspection_revision;
                }
            }

            void refresh_all_styled_nodes() {
                for (const auto id : _style_engine.node_ids()) {
                    if (_uitree.attached(_root, id))
                        apply_style_state(id, true);
                }
            }

            void apply_legacy_style(node_id id, js::value_view bag, bool theme_refresh) {
                const auto *descriptor = _types._registry.get(_uitree.type_of(id));
                if (!_uitree.inspect(id) || !descriptor)
                    throw std::invalid_argument("stale or foreign Elate control");
                std::map<std::string, prop_value, std::less<>> explicit_values;
                if (!_ctx.is_undefined(bag) && !_ctx.is_null(bag)) {
                    if (!_ctx.is_object(bag))
                        throw std::invalid_argument("style requires an object");
                    const auto props = _ctx.own_properties(bag);
                    for (std::size_t i = 0; i < props.size(); ++i) {
                        auto name = props.name(i);
                        const auto *prop = _types._registry.find_prop(_uitree.type_of(id), name);
                        if (!prop || !prop->_style)
                            throw std::invalid_argument("unsupported Elate style: " + name);
                        const auto raw = props.get(bag, i);
                        if (_ctx.is_undefined(raw.view()))
                            continue;
                        if (name == "textAlign") {
                            const auto value = _ctx.to_string(raw.view());
                            if (value != "left" && value != "center" && value != "right")
                                throw std::invalid_argument("textAlign must be left, center or right");
                            explicit_values.emplace(std::move(name), value == "left" ? 0 : value == "center" ? 1 : 2);
                        } else
                            explicit_values.emplace(std::move(name), convert_prop(*prop, raw.view()));
                    }
                }
                for (const auto &prop : descriptor->_props) {
                    if (!prop._style)
                        continue;
                    const auto it = explicit_values.find(prop._name);
                    const auto &value = it == explicit_values.end() ? *prop._default : it->second;
                    if (!apply_declared(id, prop._name, value, theme_refresh, it != explicit_values.end()))
                        throw std::invalid_argument("invalid Elate style");
                }
            }

            std::map<node_id, subscription> _clicks, _changes;
            std::map<node_id, js::value> _keys;

            bool dispatch_key(node_id target, const input::key_event &event) {
                if (_keys.empty())
                    return false;
                using enum input::key_code;
                std::string key;
                if (event._code == digit_3 && event._mods._shift)
                    key = "#";
                else if (event._mods._shift && event._code == digit_5)
                    key = "%";
                else if (event._mods._shift && event._code == digit_9)
                    key = "(";
                else if (event._mods._shift && event._code == digit_0)
                    key = ")";
                else if (const auto letter = input::ascii_key(event._code)) {
                    const auto c = *letter;
                    key = event._mods._shift && c >= 'a' && c <= 'z' ? static_cast<char>(c - ('a' - 'A')) : c;
                } else {
                    switch (event._code) {
                        case tab:
                            key = "Tab";
                            break;
                        case escape:
                            key = "Escape";
                            break;
                        case enter:
                            key = "Enter";
                            break;
                        case backspace:
                            key = "Backspace";
                            break;
                        case del:
                            key = "Delete";
                            break;
                        case left:
                            key = "ArrowLeft";
                            break;
                        case right:
                            key = "ArrowRight";
                            break;
                        case up:
                            key = "ArrowUp";
                            break;
                        case down:
                            key = "ArrowDown";
                            break;
                        case home:
                            key = "Home";
                            break;
                        case end:
                            key = "End";
                            break;
                        case page_up:
                            key = "PageUp";
                            break;
                        case page_down:
                            key = "PageDown";
                            break;
                        case f5:
                            key = "F5";
                            break;
                        case f12:
                            key = "F12";
                            break;
                        default:
                            return false;
                    }
                }
                // Snapshot the path; a child handler may reconcile or remove nodes before returning.
                std::vector<node_id> path;
                for (std::optional<node_id> id = target; id;) {
                    const auto *state = _uitree.inspect(*id);
                    if (!state)
                        break;
                    if (_keys.contains(*id))
                        path.push_back(*id);
                    id = state->_parent;
                }
                if (path.empty())
                    return false;
                auto arg = _ctx.object();
                _ctx.set(arg.view(), "key", _ctx.string(key));
                _ctx.set(arg.view(), "shiftKey", _ctx.boolean(event._mods._shift));
                _ctx.set(arg.view(), "ctrlKey", _ctx.boolean(event._mods._ctrl));
                _ctx.set(arg.view(), "altKey", _ctx.boolean(event._mods._alt));
                _ctx.set(arg.view(), "metaKey", _ctx.boolean(event._mods._super));
                _ctx.set(arg.view(), "repeat", _ctx.boolean(event._repeat));
                for (const auto id : path) {
                    const auto it = _keys.find(id);
                    if (it == _keys.end() || !_uitree.accepts_input(_root, id))
                        continue;
                    const auto listener = _ctx.dup(it->second.view());
                    const auto result = _ctx.invoke(listener.view(), arg.view());
                    const bool handled = _ctx.to_bool(result.view());
                    drain();
                    if (handled)
                        return true;
                }
                return false;
            }

            void bind_input(ui::input_router &router) {
                router.on_key_down([this](node_id id, const input::key_event &key) {
                    return dispatch_key(id, key);
                });
            }

            impl() {
                bind_input(_input);
                _ctx.bind<&impl::bridge_call>(*this);
                const auto global = _ctx.global();
                install_timers(global.view());
                install_elt_api(global.view());
                install_react_bridge(global.view());
            }

            void install_timers(js::value_view global) {
                auto perf = _ctx.object();
                register_fn(perf.view(), "now", 0, now);
                _ctx.set(global, "performance", std::move(perf));
                register_fn(global, "setTimeout", 2, timeout);
                register_fn(global, "clearTimeout", 1, cancel);
            }

            void install_elt_api(js::value_view global) {
                auto api = _ctx.object();
                auto window = _ctx.object();
                register_fn(window.view(), "configure", 5, configure_window);
                register_fn(window.view(), "setUiScale", 1, set_ui_scale);
                _ctx.set(api.view(), "window", std::move(window));
                _ctx.set(global, "elt", std::move(api));
            }

            void install_react_bridge(js::value_view global) {
                auto bridge = _ctx.object();
                register_fn(bridge.view(), "create", 1, create);
                register_fn(bridge.view(), "move", 3, move);
                register_fn(bridge.view(), "remove", 2, remove);
                register_fn(bridge.view(), "text", 2, text);
                register_fn(bridge.view(), "enabled", 2, enabled);
                register_fn(bridge.view(), "reportError", 1, report);
                register_fn(bridge.view(), "setProp", 3, set_prop);
                register_fn(bridge.view(), "setProps", 4, set_props);
                register_fn(bridge.view(), "style", 3, legacy_style);
                register_fn(bridge.view(), "loadStyleSheet", 3, load_style_sheet);
                register_fn(bridge.view(), "replaceStyleSheets", 1, replace_style_sheets);
                register_fn(bridge.view(), "clearStyleSheets", 0, clear_style_sheets);
                register_fn(bridge.view(), "applyStyle", 4, apply_node_style);
                register_fn(bridge.view(), "isAttached", 1, is_attached);
                register_fn(bridge.view(), "onKeyDown", 2, on_key_down);
                register_fn(bridge.view(), "onClick", 2, on_click);
                register_fn(bridge.view(), "onChange", 2, on_change);
                register_fn(bridge.view(), "sliderValue", 2, slider_value);
                register_fn(bridge.view(), "beginCommit", 0, begin_commit);
                register_fn(bridge.view(), "endCommit", 0, end_commit);
                _ctx.set(bridge.view(), "root", wrap(_root));
                _ctx.set(global, "__elateReactHost", std::move(bridge));
            }

            prop_value convert_prop(const prop_desc &prop, js::value_view raw_val) {
                switch (prop._kind) {
                    case prop_kind::boolean: {
                        return _ctx.to_bool(raw_val);
                    }
                    case prop_kind::integer: {
                        const auto raw = _ctx.to_double(raw_val);
                        const double lo = static_cast<double>(std::numeric_limits<int>::min());
                        const double hi = static_cast<double>(std::numeric_limits<int>::max());
                        if (!std::isfinite(raw) || raw < lo || raw > hi || !prop_in_range(prop, raw))
                            throw std::invalid_argument("integer property out of range");
                        return static_cast<int>(std::round(raw));
                    }
                    case prop_kind::number: {
                        const auto raw = _ctx.to_double(raw_val);
                        if (!std::isfinite(raw) || !prop_in_range(prop, raw))
                            throw std::invalid_argument("numeric property out of range");
                        return raw;
                    }
                    case prop_kind::spacing: {
                        const auto edges = parse_spacing(_ctx.to_string(raw_val));
                        if (!edges)
                            throw std::invalid_argument("spacing requires 1 to 4 nonnegative integer lengths");
                        return spacing_value(*edges);
                    }
                    case prop_kind::text:
                        return _ctx.to_string(raw_val);
                    case prop_kind::color: {
                        const auto color = parse_color(_ctx.to_string(raw_val));
                        if (!color)
                            throw std::invalid_argument("color must be #RGB[A], #RRGGBB[AA] or transparent");
                        return *color;
                    }
                }
                throw std::invalid_argument("unsupported Elate property kind");
            }

            void register_fn(js::value_view object, const char *name, int arity, bridge_op op) {
                _ctx.define(object, name, arity, op);
            }

            js::value wrap(node_id id) {
                auto weak = std::make_unique<handle>(handle{_uitree.weak_control(id), _reclaim._head});
                return _handle_class.make(_ctx, std::move(weak));
            }

            node_id read_control(js::value_view value) {
                const auto *weak = _handle_class.get(_ctx, value);
                const auto control = weak ? weak->_control.lock() : nullptr;
                const auto id = control ? _uitree.id_of(*control) : std::nullopt;
                if (!id)
                    throw std::invalid_argument("stale or foreign Elate control");
                return *id;
            }

            node_state require_node(node_id id) const {
                auto state = _uitree.read(id);
                if (!state)
                    throw std::invalid_argument("control does not belong to this tree");
                return std::move(*state);
            }

            void reclaim_candidates() {
                while (const auto dead = _reclaim.pop()) {
                    const auto control = dead->_control.lock();
                    if (!control)
                        continue;
                    const auto id = _uitree.id_of(*control);
                    // An uncommitted subtree is reclaimed from its root, regardless
                    // of the order in which QuickJS finalized its child wrappers.
                    if (id && *id != _root && !_uitree.inspect(*id)->_parent)
                        remove_subtree(*id);
                }
            }

            void remove_subtree(node_id id) {
                std::vector<node_id> children{id};
                for (std::size_t i = 0; i < children.size(); ++i) {
                    for (auto child : _uitree.inspect(children[i])->_children)
                        children.push_back(child);
                }
                _uitree.remove(id);
                for (const auto child : children) {
                    _clicks.erase(child);
                    _changes.erase(child);
                    _keys.erase(child);
                    _live_props.erase(child);
                    _style_engine.remove_node(child);
                    _native_traces.erase(child);
                    _tool_tags.erase(child);
                    std::erase_if(_window_records, [child](const auto &item) {
                        return item._node == child;
                    });
                }
            }

            void refresh_window_parents(node_id moved) {
                for (auto &record : _window_records) {
                    std::optional<node_id> parent;
                    const auto *state = _uitree.inspect(record._node);
                    auto current = state ? state->_parent : std::nullopt;
                    while (current) {
                        const auto ancestor =
                            std::find_if(_window_records.begin(), _window_records.end(), [&](const auto &item) {
                                return item._node == *current;
                            });
                        if (ancestor != _window_records.end()) {
                            parent = ancestor->_node;
                            break;
                        }
                        const auto *node = _uitree.inspect(*current);
                        current = node ? node->_parent : std::nullopt;
                    }
                    if (record._node == moved || record._parent_window != parent) {
                        record._parent_window = parent;
                        ++record._generation;
                    }
                }
            }

            js::value bridge_call(js::args arg, int op) {
                switch (op) {
                    case create: {
                        const auto name = _ctx.to_string(arg[0]);
                        const auto type = _types._registry.find(name);
                        if (!type)
                            throw std::invalid_argument("unsupported Elate control: " + name);
                        const auto id = _uitree.create(*type);
                        try {
                            if (name == "window")
                                _window_records.push_back({id, {}, {}, "embedded", 1});
                            return wrap(id);
                        } catch (...) {
                            std::erase_if(_window_records, [id](const auto &record) {
                                return record._node == id;
                            });
                            _uitree.remove(id);
                            throw;
                        }
                    }
                    case move: {
                        const auto parent = read_control(arg[0]), child = read_control(arg[1]);
                        if (child == _root)
                            throw std::invalid_argument("cannot reparent the host root");
                        std::optional<std::size_t> index;
                        if (!_ctx.is_undefined(arg[2])) {
                            const auto before = read_control(arg[2]);
                            const auto siblings = require_node(parent)._children;
                            const auto target = std::find(siblings.begin(), siblings.end(), before);
                            if (target == siblings.end())
                                throw std::invalid_argument("reference is not a child");
                            if (child == before)
                                return _ctx.undefined();
                            index = static_cast<std::size_t>(target - siblings.begin());
                            if (std::find(siblings.begin(), target, child) != target)
                                --*index;
                        }
                        if (!_uitree.insert(parent, child, index))
                            throw std::invalid_argument("invalid child insertion");
                        refresh_window_parents(child);
                        std::vector<node_id> pending{child};
                        while (!pending.empty()) {
                            const auto id = pending.back();
                            pending.pop_back();
                            if (_style_engine.has_node(id))
                                apply_resolved_node_style(id, true);
                            if (const auto *state = _uitree.inspect(id))
                                pending.insert(pending.end(), state->_children.begin(), state->_children.end());
                        }
                        return _ctx.undefined();
                    }
                    case remove: {
                        const auto parent = read_control(arg[0]);
                        const auto id = read_control(arg[1]);
                        if (id == _root || require_node(id)._parent != parent)
                            throw std::invalid_argument("control is not a child of the supplied parent");
                        remove_subtree(id);
                        return _ctx.undefined();
                    }
                    case on_key_down: {
                        const auto id = read_control(arg[0]);
                        if (!_uitree.attached(_root, id))
                            throw std::invalid_argument("key handler requires an attached control");
                        if (_ctx.is_function(arg[1]))
                            _keys.insert_or_assign(id, _ctx.dup(arg[1]));
                        else
                            _keys.erase(id);
                        return _ctx.undefined();
                    }
                    case on_click: {
                        const auto id = read_control(arg[0]);
                        const auto type = _uitree.type_name(id);
                        if (!_uitree.attached(_root, id) || (type != "button" && type != "iconButton"))
                            throw std::invalid_argument("onClick requires an attached button");
                        if (!_ctx.is_function(arg[1])) {
                            _clicks.erase(id);
                            return _ctx.undefined();
                        }
                        auto callable = std::make_shared<js::value>(_ctx.dup(arg[1]));
                        auto token = _uitree.control(id)->on<event::ctrl::click>([this, callable](const auto &) {
                            _ctx.call(callable->view());
                        });
                        _clicks.insert_or_assign(id, std::move(token));
                        return _ctx.undefined();
                    }
                    case slider_value: {
                        const auto id = read_control(arg[0]);
                        auto *slider = dynamic_cast<ui::slider *>(_uitree.control(id));
                        if (!slider)
                            throw std::invalid_argument("sliderValue requires a slider");
                        const bool controlled = !_ctx.is_undefined(arg[1]);
                        if (controlled) {
                            const auto *prop = _types._registry.find_prop(_uitree.type_of(id), "value");
                            const auto value = convert_prop(*prop, arg[1]);
                            slider = dynamic_cast<ui::slider *>(_uitree.control(id));
                            if (!slider || !apply_declared(id, "value", value))
                                throw std::invalid_argument("stale or foreign Elate slider");
                        } else if (const auto it = _live_props.find(id); it != _live_props.end()) {
                            if (it->second.erase("value"))
                                ++_inspection_revision;
                        }
                        slider->set_controlled(controlled);
                        return _ctx.undefined();
                    }
                    case on_change: {
                        const auto id = read_control(arg[0]);
                        const auto type = _uitree.type_name(id);
                        if (!_uitree.attached(_root, id) || (type != "slider" && type != "gradientField"))
                            throw std::invalid_argument("onChange requires an attached slider");
                        if (!_ctx.is_function(arg[1])) {
                            _changes.erase(id);
                            return _ctx.undefined();
                        }
                        auto callable = std::make_shared<js::value>(_ctx.dup(arg[1]));
                        auto token = _uitree.control(id)->on<event::ctrl::value_change>(
                            [this, callable](const event::ctrl::value_change &event) {
                                if (event._y) {
                                    auto point = _ctx.object();
                                    _ctx.set(point.view(), "x", _ctx.number(event._value));
                                    _ctx.set(point.view(), "y", _ctx.number(*event._y));
                                    _ctx.call(callable->view(), point.view());
                                    return;
                                }
                                const auto value = _ctx.number(event._value);
                                _ctx.call(callable->view(), value.view());
                            });
                        _changes.insert_or_assign(id, std::move(token));
                        return _ctx.undefined();
                    }
                    case begin_commit:
                        if (std::exchange(_committing, true))
                            throw std::logic_error("nested React commit");
                        return _ctx.null();
                    case end_commit:
                        _committing = false;
                        return _ctx.undefined();
                    case inspect_source:
                        return _ctx.integer(register_source(_ctx.to_string(arg[0]), _ctx.to_string(arg[1])));
                    case mark_tool: {
                        const auto id = read_control(arg[0]);
                        auto tag = _ctx.to_string(arg[1]);
                        if (!_on_message || tag.size() > 128)
                            throw std::invalid_argument("invalid tool tag");
                        if (tag.empty())
                            _tool_tags.erase(id);
                        else
                            _tool_tags.insert_or_assign(id, std::move(tag));
                        return _ctx.undefined();
                    }
                    case inspect_begin:
                        _inspection_draft.clear();
                        _inspection_ids.clear();
                        return _ctx.undefined();
                    case inspect_row: {
                        const auto id = _ctx.to_int32(arg[0]);
                        const auto parent = _ctx.to_int32(arg[1]);
                        if (id <= 0 || (parent && !_inspection_ids.contains(parent)) ||
                            !_inspection_ids.insert(id).second || _inspection_draft.size() >= 4096)
                            throw std::invalid_argument("invalid React inspection tree");
                        auto name = _ctx.to_string(arg[2]);
                        if (name.empty() || name.size() > 1024)
                            throw std::invalid_argument("invalid React inspection node name");
                        std::optional<node_id> native;
                        if (!_ctx.is_undefined(arg[3])) {
                            const auto control = read_control(arg[3]);
                            if (control != _root && _uitree.attached(_root, control))
                                native = control;
                        }
                        std::vector<react_inspect_prop> props;
                        if (_ctx.is_object(arg[4])) {
                            const auto entries = _ctx.own_properties(arg[4]);
                            for (std::size_t i = 0; i < std::min<std::size_t>(entries.size(), 12); ++i) {
                                auto key = entries.name(i);
                                auto val = entries.get(arg[4], i);
                                auto text = _ctx.to_string(val.view());
                                if (key.size() <= 512 && text.size() <= 1024)
                                    props.push_back({std::move(key), std::move(text)});
                            }
                        }
                        std::optional<react_source_location> source;
                        if (!_ctx.is_undefined(arg[5])) {
                            const auto file = _ctx.to_int32(arg[5]), line = _ctx.to_int32(arg[6]),
                                       column = _ctx.to_int32(arg[7]);
                            if (file > 0 && static_cast<std::size_t>(file) <= _sources.size()) {
                                const auto &doc = _sources[file - 1];
                                if (doc.jsx_at(line, column))
                                    source = react_source_location{file, line, column};
                            }
                        }
                        _inspection_draft.push_back({id, parent, std::move(name), native, std::move(props), source});
                        return _ctx.undefined();
                    }
                    case inspect_end:
                        _inspection_tree.swap(_inspection_draft);
                        _inspection_draft.clear();
                        _inspection_ids.clear();
                        _has_inspection_tree = true;
                        ++_inspection_revision;
                        return _ctx.undefined();
                    case set_prop: {
                        const auto id = read_control(arg[0]);
                        const auto prop_name = _ctx.to_string(arg[1]);
                        const auto *prop = _types._registry.find_prop(_uitree.type_of(id), prop_name);
                        if (!prop)
                            throw std::invalid_argument("unsupported Elate property: " + prop_name);
                        const auto value = convert_prop(*prop, arg[2]);
                        if (!apply_declared(id, prop_name, value))
                            throw std::invalid_argument("stale or foreign Elate control");
                        return _ctx.undefined();
                    }
                    case is_attached: {
                        const auto *weak = _handle_class.get(_ctx, arg[0]);
                        const auto control = weak ? weak->_control.lock() : nullptr;
                        const auto node = control ? _uitree.id_of(*control) : std::nullopt;
                        return _ctx.integer(node && _uitree.attached(_root, *node));
                    }
                    case load_style_sheet: {
                        const auto source = _ctx.to_string(arg[0]);
                        const auto filename = _ctx.to_string(arg[1]);
                        const bool built_in = !_ctx.is_undefined(arg[2]) && _ctx.to_bool(arg[2]);
                        _style_engine.load_stylesheet(source, filename, built_in);
                        refresh_all_styled_nodes();
                        return _ctx.undefined();
                    }
                    case replace_style_sheets: {
                        if (!_ctx.is_object(arg[0]))
                            throw std::invalid_argument("replaceStyleSheets requires an array");
                        std::vector<ui::style::stylesheet_input> sheets;
                        const auto entries = _ctx.own_properties(arg[0]);
                        sheets.reserve(entries.size());
                        for (std::size_t i = 0; i < entries.size(); ++i) {
                            const auto entry = entries.get(arg[0], i);
                            const auto fields = _ctx.own_properties(entry.view());
                            if (fields.size() < 2)
                                throw std::invalid_argument("stylesheet entry requires source and filename");
                            const auto source = fields.get(entry.view(), 0);
                            const auto filename = fields.get(entry.view(), 1);
                            sheets.push_back({_ctx.to_string(source.view()), _ctx.to_string(filename.view())});
                        }
                        _style_engine.replace_stylesheets(std::move(sheets));
                        refresh_all_styled_nodes();
                        return _ctx.undefined();
                    }
                    case clear_style_sheets:
                        _style_engine.clear_stylesheets();
                        refresh_all_styled_nodes();
                        return _ctx.undefined();
                    case legacy_style: {
                        const auto id = read_control(arg[0]);
                        const bool theme_refresh = _inspecting && _ctx.to_bool(arg[2]);
                        apply_legacy_style(id, arg[1], theme_refresh);
                        return _ctx.undefined();
                    }
                    case apply_node_style: {
                        const auto id = read_control(arg[0]);
                        const auto class_name = (_ctx.is_undefined(arg[1]) || _ctx.is_null(arg[1]))
                                                    ? std::string{}
                                                    : _ctx.to_string(arg[1]);
                        auto inline_decls = parse_authored_bag(id, arg[2], true);
                        auto attr_decls = parse_authored_bag(id, arg[3], true);
                        _style_engine.set_node_styles(id, std::move(class_name), std::move(inline_decls),
                                                      std::move(attr_decls));
                        apply_resolved_node_style(id, false);
                        return _ctx.undefined();
                    }
                    case set_props: {
                        const auto id = read_control(arg[0]);
                        const auto bag = arg[1];
                        if (!_ctx.is_object(bag))
                            throw std::invalid_argument("setProps requires an object");
                        const auto type = _uitree.type_of(id);
                        const bool is_window = _uitree.type_name(id) == "window";
                        const auto props = _ctx.own_properties(bag);
                        const bool theme_refresh = _inspecting && _ctx.to_bool(arg[2]);
                        const auto authored = arg[3];
                        const bool explicit_layout = _inspecting && _ctx.is_object(authored);
                        std::set<std::string, std::less<>> names;
                        if (explicit_layout) {
                            const auto source = _ctx.own_properties(authored);
                            for (std::size_t i = 0; i < source.size(); ++i) {
                                const auto flag = source.get(authored, i);
                                if (!_ctx.is_undefined(flag.view()))
                                    names.insert(source.name(i));
                            }
                        }
                        std::vector<std::pair<std::string, prop_value>> pending;
                        pending.reserve(props.size());
                        for (std::size_t i = 0; i < props.size(); ++i) {
                            auto prop_name = props.name(i);
                            if (is_window && (prop_name == "windowTitle" || prop_name == "windowMode")) {
                                auto raw = props.get(bag, i);
                                auto value = _ctx.to_string(raw.view());
                                if (prop_name == "windowMode" && value != "embedded" && value != "owned")
                                    throw std::invalid_argument("invalid nested Window mode");
                                if (!_uitree.inspect(id))
                                    throw std::invalid_argument("stale or foreign Elate control");
                                const auto it = std::find_if(_window_records.begin(), _window_records.end(),
                                                             [id](const auto &item) {
                                                                 return item._node == id;
                                                             });
                                if (it == _window_records.end())
                                    throw std::logic_error("nested Window record is missing");
                                auto &record = *it;
                                if (prop_name == "windowTitle")
                                    record._title = std::move(value);
                                else {
                                    if (record._mode != value)
                                        record._closed = false;
                                    record._mode = std::move(value);
                                }
                                ++record._generation;
                                continue;
                            }
                            const auto *prop = _types._registry.find_prop(type, prop_name);
                            if (!prop)
                                throw std::invalid_argument("unsupported Elate property: " + prop_name);
                            const auto raw_val = props.get(bag, i);
                            pending.emplace_back(std::move(prop_name), convert_prop(*prop, raw_val.view()));
                        }
                        if (!_uitree.inspect(id))
                            throw std::invalid_argument("stale or foreign Elate control");
                        for (const auto &[prop_name, value] : pending) {
                            if (!apply_declared(id, prop_name, value, theme_refresh,
                                                !explicit_layout || names.contains(prop_name)))
                                throw std::invalid_argument("stale or foreign Elate control");
                        }
                        return _ctx.undefined();
                    }
                    case text: {
                        auto value = _ctx.to_string(arg[1]);
                        _uitree.set_text(read_control(arg[0]), std::move(value));
                        return _ctx.undefined();
                    }
                    case enabled: {
                        const auto flag = _ctx.to_bool(arg[1]);
                        apply_declared(read_control(arg[0]), "enabled", flag);
                        return _ctx.undefined();
                    }
                    case now:
                        return _ctx.number(std::chrono::duration<double, std::milli>(clock::now() - _start).count());
                    case timeout: {
                        if (!_ctx.is_function(arg[0]))
                            throw std::invalid_argument("timer requires a callback");
                        auto ms = _ctx.is_undefined(arg[1]) ? 0.0 : _ctx.to_double(arg[1]);
                        if (!std::isfinite(ms))
                            ms = 0;
                        ms = std::clamp(ms, 0.0, 2147483647.0);
                        if (_timer_id == std::numeric_limits<int>::max())
                            throw std::overflow_error("timer ID exhausted");
                        const auto id = ++_timer_id;
                        const auto due = clock::now() + std::chrono::milliseconds(static_cast<int>(ms));
                        auto it = _timers.emplace(id, timer{due, _ctx.dup(arg[0])}).first;
                        try {
                            _schedule.emplace(due, id);
                        } catch (...) {
                            _timers.erase(it);
                            throw;
                        }
                        return _ctx.integer(id);
                    }
                    case cancel: {
                        const auto id = _ctx.to_int32(arg[0]);
                        if (auto item = _timers.find(id); item != _timers.end()) {
                            _schedule.erase({item->second._due, id});
                            _timers.erase(item);
                        }
                        return _ctx.undefined();
                    }
                    case configure_window: {
                        const auto name = _ctx.to_string(arg[1]);
                        auto mode = ui::wnd_decor::system;
                        if (name == "custom")
                            mode = ui::wnd_decor::custom;
                        else if (name == "none")
                            mode = ui::wnd_decor::none;
                        else if (name != "system")
                            throw std::invalid_argument("invalid window decorations");
                        const auto mode_name =
                            _ctx.is_undefined(arg[4]) ? std::string{"top_level"} : _ctx.to_string(arg[4]);
                        if (mode_name != "top_level" && mode_name != "embedded" && mode_name != "owned")
                            throw std::invalid_argument("invalid window mode");
                        if (mode_name != "top_level")
                            throw std::logic_error("nested Window mode requires a window host");
                        auto title = _ctx.to_string(arg[0]);
                        if (title.find('\0') != std::string::npos)
                            throw std::invalid_argument("window title contains a NUL");
                        const bool has_w = !_ctx.is_undefined(arg[2]);
                        const bool has_h = !_ctx.is_undefined(arg[3]);
                        if (has_w != has_h)
                            throw std::invalid_argument("window width and height must both be specified");
                        elt::szf next_sz = _window_sealed ? _window_client_sz : elt::szf{640, 480};
                        if (has_w) {
                            const auto width = _ctx.to_double(arg[2]);
                            const auto height = _ctx.to_double(arg[3]);
                            if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || height < 1 ||
                                width > 16383 || height > 16383)
                                throw std::invalid_argument("window size must be 1–16383 logical units");
                            next_sz = {static_cast<float>(width), static_cast<float>(height)};
                        }
                        if (_window_sealed) {
                            if (mode != _window_decor || next_sz != _window_client_sz)
                                throw std::logic_error(
                                    "changing window creation options after opening is not supported");
                            if (title != _window_title) {
                                if (_on_window_title)
                                    _on_window_title(title);
                                _window_title = std::move(title);
                            }
                            return _ctx.undefined();
                        }
                        _window_title = std::move(title);
                        _window_decor = mode;
                        _window_client_sz = next_sz;
                        return _ctx.undefined();
                    }
                    case set_ui_scale: {
                        auto scale = _ctx.to_double(arg[0]);
                        if (!std::isfinite(scale))
                            throw std::invalid_argument("UI scale must be finite");
                        scale = std::clamp(scale, 0.5, 3.0);
                        const auto next = static_cast<float>(scale);
                        _window_ui_scale = next;
                        if (_window_sealed)
                            if (_on_ui_scale)
                                _on_ui_scale(next);
                        return _ctx.undefined();
                    }
                    case post_message:
                        if (_on_message)
                            _on_message(_ctx.to_string(arg[0]));
                        return _ctx.undefined();
                    case receive_message:
                        if (!_ctx.is_function(arg[0]))
                            throw std::invalid_argument("message listener must be a function");
                        _receive_message.emplace(_ctx.dup(arg[0]));
                        return _ctx.undefined();
                    case report:
                        _reported_error = _ctx.to_string(arg[0]);
                        return _ctx.undefined();
                }
                throw std::logic_error("unknown Elate bridge operation");
            }

            void drain() {
                for (unsigned steps = 0; steps < 10000; ++steps) {
                    if (!_committing)
                        reclaim_candidates();
                    if (!_reported_error.empty())
                        throw std::runtime_error(std::exchange(_reported_error, {}));
                    if (_runtime.run_job())
                        continue;
                    if (_schedule.empty() || _schedule.begin()->first > clock::now())
                        return;
                    const auto next = _timers.find(_schedule.begin()->second);
                    _schedule.erase(_schedule.begin());
                    auto callback = std::move(next->second._callback);
                    _timers.erase(next);
                    _ctx.call(callback.view());
                }
                throw std::runtime_error("QuickJS task budget exhausted");
            }
    };

    react_host::react_host() : _impl(std::make_unique<impl>()) {}

    react_host::~react_host() = default;

    const core::uitree &react_host::uitree() const {
        return _impl->_uitree;
    }

    node_id react_host::root() const {
        return _impl->_root;
    }

    ui::ctrl_scene &react_host::controls() {
        return _impl->_controls;
    }

    ui::input_router &react_host::input() {
        return _impl->_input;
    }

    void react_host::evaluate(std::string_view trusted_script) {
        _impl->_ctx.evaluate(trusted_script);
        drain_ready_tasks();
    }

    void react_host::evaluate_modules(build::mod_graph trusted_modules) {
        _impl->_ctx.evaluate_modules(std::move(trusted_modules));
        drain_ready_tasks();
    }

    ui::wnd_decor react_host::take_window_decor() {
        _impl->_window_sealed = true;
        return _impl->_window_decor;
    }

    std::string_view react_host::window_title() const noexcept {
        return _impl->_window_title;
    }

    elt::szf react_host::window_client_sz() const noexcept {
        return _impl->_window_client_sz;
    }

    float react_host::window_ui_scale() const noexcept {
        return _impl->_window_ui_scale;
    }

    void react_host::on_window_title(std::function<void(std::string_view)> callback) {
        _impl->_on_window_title = std::move(callback);
    }

    void react_host::on_ui_scale(std::function<void(float)> callback) {
        _impl->_on_ui_scale = std::move(callback);
    }

    std::unique_ptr<ui::input_router> react_host::create_window_input(const ui::ctrl_scene &scene) {
        auto router = std::make_unique<ui::input_router>(scene);
        _impl->bind_input(*router);
        return router;
    }

    bool react_host::close_window(node_id node) {
        const auto found =
            std::find_if(_impl->_window_records.begin(), _impl->_window_records.end(), [node](const auto &record) {
                return record._node == node;
            });
        if (found == _impl->_window_records.end())
            return false;
        if (!found->_closed) {
            found->_closed = true;
            ++found->_generation;
        }
        return true;
    }

    bool react_host::click(node_id id) {
        const auto invoked = input().dispatch_click(id);
        drain_ready_tasks();
        return invoked;
    }

    void react_host::on_message(std::function<void(std::string_view)> callback) {
        auto &self = *_impl;
        self._on_message = std::move(callback);
        self._receive_message.reset();
        auto global = self._ctx.global();
        if (!self._on_message) {
            self._ctx.set(global.view(), "__eltMessages", self._ctx.undefined());
            return;
        }
        auto api = self._ctx.object();
        self.register_fn(api.view(), "mark", 2, impl::mark_tool);
        self.register_fn(api.view(), "post", 1, impl::post_message);
        self.register_fn(api.view(), "listen", 1, impl::receive_message);
        self._ctx.set(global.view(), "__eltMessages", std::move(api));
    }

    bool react_host::send_message(std::string_view text) {
        if (!_impl->_on_message || !_impl->_receive_message)
            return false;
        const auto listener = _impl->_ctx.dup(_impl->_receive_message->view());
        const auto arg = _impl->_ctx.string(text);
        const auto result = _impl->_ctx.invoke(listener.view(), arg.view());
        const bool handled = _impl->_ctx.to_bool(result.view());
        drain_ready_tasks();
        return handled;
    }

    void react_host::enable_inspection() {
        _impl->enable_inspection();
    }

    bool react_host::has_inspection_tree() const noexcept {
        return _impl->_has_inspection_tree;
    }

    const react_source_file *react_host::inspection_source(int file) const noexcept {
        return file > 0 && static_cast<std::size_t>(file) <= _impl->_sources.size() ? &_impl->_sources[file - 1]
                                                                                    : nullptr;
    }

    std::span<const react_inspect_node> react_host::inspection_tree() const noexcept {
        return _impl->_inspection_tree;
    }

    std::span<const react_window_record> react_host::window_records() const noexcept {
        return _impl->_window_records;
    }

    std::unique_ptr<ui::ctrl_scene> react_host::create_window_scene(core::node_id node) const {
        const auto found =
            std::find_if(_impl->_window_records.begin(), _impl->_window_records.end(), [node](const auto &record) {
                return record._node == node;
            });
        if (found == _impl->_window_records.end() || !_impl->_uitree.inspect(node))
            throw std::invalid_argument("nested Window record is stale or foreign");
        return std::make_unique<ui::ctrl_scene>(const_cast<core::uitree &>(_impl->_uitree), node, true);
    }

    std::uint64_t react_host::inspection_revision() const noexcept {
        return _impl->_inspection_revision;
    }

    std::uint64_t react_host::style_revision() const noexcept {
        return _impl->_style_engine.revision();
    }

    std::vector<live_property> react_host::live_properties(node_id id) const {
        std::vector<live_property> result;
        const auto *item = _impl->_uitree.inspect(id);
        const auto *object = _impl->_uitree.control(id);
        const auto *type = _impl->_types._registry.get(_impl->_uitree.type_of(id));
        if (!item || !object || !type || id == _impl->_root || !_impl->_uitree.attached(_impl->_root, id))
            return result;
        const auto authored = [&](std::string_view name) {
            const auto *prop = _impl->find_live_prop(id, name);
            return prop && prop->_authored;
        };
        result.push_back({"enabled", prop_kind::boolean, item->_enabled, live_prop_modified(id, "enabled"),
                          item->_enabled, false, !item->_enabled});
        for (const auto &p : type->_props)
            if (p._read) {
                auto value = p._read(*object);
                const auto is_default = p._default && value == *p._default;
                result.push_back({p._name, p._kind, std::move(value), live_prop_modified(id, p._name), is_default,
                                  p._style, authored(p._name)});
            }
        return result;
    }

    std::string_view react_host::tool_tag(node_id id) const noexcept {
        const auto it = _impl->_tool_tags.find(id);
        return it == _impl->_tool_tags.end() ? std::string_view{} : std::string_view(it->second);
    }

    std::string_view react_host::style_sources(node_id id) const noexcept {
        if (const auto it = _impl->_native_traces.find(id); it != _impl->_native_traces.end())
            return std::string_view(it->second);
        return {};
    }

    bool react_host::change_style_source(node_id id, std::string_view command) {
        if (!_impl->_inspecting || _impl->_committing || !_impl->_uitree.attached(_impl->_root, id))
            return false;
        if (command.size() > 512)
            return false;
        if (_impl->_style_engine.has_node(id)) {
            if (!_impl->_style_engine.apply_command(id, command))
                return false;
            _impl->apply_resolved_node_style(id, true);
            return true;
        }
        return false;
    }

    bool react_host::live_prop_modified(node_id id, std::string_view name) const {
        const auto *prop = _impl->find_live_prop(id, name);
        return prop && prop->_modified;
    }

    bool react_host::reset_live_prop(node_id id, std::string_view name) {
        auto *prop = _impl->find_live_prop(id, name);
        if (!prop || _impl->_committing || id == _impl->_root || !_impl->_uitree.attached(_impl->_root, id) ||
            !_impl->apply_property(id, name, prop->_declared, prop->_authored))
            return false;
        if (std::exchange(prop->_modified, false))
            ++_impl->_inspection_revision;
        return true;
    }

    bool react_host::set_live_prop(node_id id, std::string_view name, const core::prop_value &value) {
        if (_impl->_committing || id == _impl->_root || !_impl->_uitree.attached(_impl->_root, id))
            return false;
        auto *prop = _impl->find_live_prop(id, name);
        const auto *desc = _impl->_types._registry.find_prop(_impl->_uitree.type_of(id), name);
        const auto *edges = desc && desc->_kind == prop_kind::spacing ? std::get_if<insets>(&value) : nullptr;
        const auto canonical = edges ? std::optional{spacing_value(*edges)} : std::nullopt;
        const auto &normalized = canonical ? *canonical : value;
        std::optional<core::prop_value> original;
        if (!prop && _impl->_inspecting) {
            if (name == "enabled")
                original = _impl->_uitree.inspect(id)->_enabled;
            else if (desc && desc->_read)
                original = desc->_read(*_impl->_uitree.control(id));
        }
        if (!_impl->apply_property(id, name, normalized))
            return false;
        const bool optional = desc && desc->_unset;
        if (prop) {
            const bool modified = prop->_declared != normalized || (!prop->_authored && optional);
            if (std::exchange(prop->_modified, modified) != modified)
                ++_impl->_inspection_revision;
        } else if (original && (*original != normalized || optional)) {
            _impl->_live_props[id].emplace(std::string(name), impl::live_prop{std::move(*original), true, false});
            ++_impl->_inspection_revision;
        }
        return true;
    }

    void react_host::collect_garbage() {
        _impl->_runtime.collect();
        if (!_impl->_committing)
            _impl->reclaim_candidates();
    }

    bool react_host::committing() const noexcept {
        return _impl->_committing;
    }

    void react_host::drain_ready_tasks() {
        _impl->drain();
    }

    std::optional<std::chrono::milliseconds> react_host::next_task_delay() const {
        using namespace std::chrono;
        if ((_impl->_reclaim._head && !_impl->_committing) || _impl->_runtime.has_jobs() ||
            !_impl->_reported_error.empty())
            return milliseconds::zero();
        if (_impl->_schedule.empty())
            return std::nullopt;
        return std::max(milliseconds::zero(), ceil<milliseconds>(_impl->_schedule.begin()->first - impl::clock::now()));
    }

}  // namespace elt::runtime
