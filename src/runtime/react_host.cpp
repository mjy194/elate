#include <algorithm>
#include <chrono>
#include <cmath>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl/slider.hpp>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

#include "js/engine.hpp"

namespace elt::runtime {
    using namespace core;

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
            node_id _root = _uitree.create(*_types._registry.find("view"), node_kind::view);
            ui::ctrl_scene _controls{_uitree, _root};
            std::map<int, timer> _timers;
            std::set<std::pair<clock::time_point, int>> _schedule;
            int _timer_id = 0;
            std::string _reported_error;
            std::string _window_title{"Elate"};
            ui::wnd_decor _window_decor{ui::wnd_decor::custom};
            elt::szf _window_client_sz{640, 480};
            std::function<void(std::string_view)> _on_window_title;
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
                set_prop,
                set_props,
                on_click,
                on_change,
                slider_value,
                begin_commit,
                end_commit
            };

            bool _committing{};

            std::map<node_id, subscription> _clicks, _changes;

            impl() {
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
                register_fn(window.view(), "configure", 4, configure_window);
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
                register_fn(bridge.view(), "setProps", 2, set_props);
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
                    case prop_kind::text:
                        return _ctx.to_string(raw_val);
                    case prop_kind::color:
                        throw std::invalid_argument("color property conversion not yet supported in JS");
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
                }
            }

            js::value bridge_call(js::args arg, int op) {
                switch (op) {
                    case create: {
                        const auto name = _ctx.to_string(arg[0]);
                        const auto type = _types._registry.find(name);
                        if (!type)
                            throw std::invalid_argument("unsupported Elate control: " + name);
                        constexpr std::pair<std::string_view, node_kind> kinds[]{
                            {"view", node_kind::view},     {"text", node_kind::text}, {"button", node_kind::button},
                            {"column", node_kind::column}, {"row", node_kind::row},   {"grid", node_kind::grid},
                            {"slider", node_kind::slider}};
                        const auto match = std::find_if(std::begin(kinds), std::end(kinds), [&](const auto &entry) {
                            return entry.first == name;
                        });
                        if (match == std::end(kinds))
                            throw std::invalid_argument("unknown Elate control kind: " + name);
                        const auto kind = match->second;
                        const auto id = _uitree.create(*type, kind);
                        try {
                            return wrap(id);
                        } catch (...) {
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
                    case on_click: {
                        const auto id = read_control(arg[0]);
                        if (!_uitree.attached(_root, id) || require_node(id)._kind != node_kind::button)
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
                            if (!slider || !_uitree.set_prop(id, "value", value))
                                throw std::invalid_argument("stale or foreign Elate slider");
                        }
                        slider->set_controlled(controlled);
                        return _ctx.undefined();
                    }
                    case on_change: {
                        const auto id = read_control(arg[0]);
                        if (!_uitree.attached(_root, id) || require_node(id)._kind != node_kind::slider)
                            throw std::invalid_argument("onChange requires an attached slider");
                        if (!_ctx.is_function(arg[1])) {
                            _changes.erase(id);
                            return _ctx.undefined();
                        }
                        auto callable = std::make_shared<js::value>(_ctx.dup(arg[1]));
                        auto token = _uitree.control(id)->on<event::ctrl::value_change>(
                            [this, callable](const event::ctrl::value_change &event) {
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
                    case set_prop: {
                        const auto id = read_control(arg[0]);
                        const auto prop_name = _ctx.to_string(arg[1]);
                        const auto *prop = _types._registry.find_prop(_uitree.type_of(id), prop_name);
                        if (!prop)
                            throw std::invalid_argument("unsupported Elate property: " + prop_name);
                        const auto value = convert_prop(*prop, arg[2]);
                        if (!_uitree.set_prop(id, prop_name, value))
                            throw std::invalid_argument("stale or foreign Elate control");
                        return _ctx.undefined();
                    }
                    case set_props: {
                        const auto id = read_control(arg[0]);
                        const auto bag = arg[1];
                        if (!_ctx.is_object(bag))
                            throw std::invalid_argument("setProps requires an object");
                        const auto type = _uitree.type_of(id);
                        const auto props = _ctx.own_properties(bag);
                        std::vector<std::pair<std::string, prop_value>> pending;
                        pending.reserve(props.size());
                        for (std::size_t i = 0; i < props.size(); ++i) {
                            auto prop_name = props.name(i);
                            const auto *prop = _types._registry.find_prop(type, prop_name);
                            if (!prop)
                                throw std::invalid_argument("unsupported Elate property: " + prop_name);
                            const auto raw_val = props.get(bag, i);
                            pending.emplace_back(std::move(prop_name), convert_prop(*prop, raw_val.view()));
                        }
                        if (!_uitree.inspect(id))
                            throw std::invalid_argument("stale or foreign Elate control");
                        for (const auto &[prop_name, value] : pending) {
                            if (!_uitree.set_prop(id, prop_name, value))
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
                        _uitree.set_enabled(read_control(arg[0]), flag);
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

    void react_host::evaluate(std::string_view trusted_script) {
        _impl->_ctx.evaluate(trusted_script);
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

    void react_host::on_window_title(std::function<void(std::string_view)> callback) {
        _impl->_on_window_title = std::move(callback);
    }

    bool react_host::click(node_id id) {
        const auto invoked = _impl->_controls.dispatch_click(id);
        drain_ready_tasks();
        return invoked;
    }

    bool react_host::set_live_prop(node_id id, std::string_view name, const core::prop_value &value) {
        if (_impl->_committing || id == _impl->_root || !_impl->_uitree.attached(_impl->_root, id))
            return false;
        if (name == "enabled") {
            const auto *enabled = std::get_if<bool>(&value);
            return enabled && _impl->_uitree.set_enabled(id, *enabled);
        }
        return _impl->_uitree.set_prop(id, name, value);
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
