#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <elt/runtime/qjs_host.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace elt::runtime {
    using namespace core;

    struct qjs_host::impl {
            using clock = std::chrono::steady_clock;

            struct timer {
                    clock::time_point _due;
                    JSValue _callback;
            };

            struct builtin_registry {
                    core::type_registry _registry;

                    builtin_registry() {
                        ui::register_builtin_ctrls(_registry);
                    }
            };

            JSRuntime *_runtime = nullptr;
            JSContext *_ctx = nullptr;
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
                begin_commit,
                end_commit
            };

            bool _committing{};

            struct handle {
                    std::weak_ptr<ctrl> _control;
                    handle *_next{};
            };

            handle *_reclaim{};
            std::map<node_id, subscription> _clicks;

            static JSClassID handle_class() {
                static const auto id = [] {
                    JSClassID next{};
                    JS_NewClassID(&next);
                    return next;
                }();
                return id;
            }

            static void finalize_handle(JSRuntime *rt, JSValue value) noexcept {
                auto *dead = static_cast<handle *>(JS_GetOpaque(value, handle_class()));
                if (!dead)
                    return;
                auto &self = *static_cast<impl *>(JS_GetRuntimeOpaque(rt));
                dead->_next = std::exchange(self._reclaim, dead);
            }

            struct js_value {
                    JSContext *_ctx;
                    JSValue _value;

                    ~js_value() {
                        JS_FreeValue(_ctx, _value);
                    }
            };

            struct prop_enum_guard {
                    JSContext *_ctx;
                    JSPropertyEnum *_props;
                    uint32_t _count;

                    ~prop_enum_guard() {
                        for (uint32_t i = 0; i < _count; ++i)
                            JS_FreeAtom(_ctx, _props[i].atom);
                        js_free(_ctx, _props);
                    }
            };

            impl() {
                _runtime = JS_NewRuntime();
                if (!_runtime)
                    throw std::bad_alloc{};
                _ctx = JS_NewContext(_runtime);
                if (!_ctx) {
                    JS_FreeRuntime(_runtime);
                    throw std::bad_alloc{};
                }
                try {
                    JS_SetContextOpaque(_ctx, this);
                    JS_SetRuntimeOpaque(_runtime, this);
                    const JSClassDef def{"ElateControl", finalize_handle, nullptr, nullptr, nullptr};
                    if (JS_NewClass(_runtime, handle_class(), &def) < 0)
                        throw std::bad_alloc{};
                    js_value global{_ctx, JS_GetGlobalObject(_ctx)};
                    install_timers(global._value);
                    install_elt_api(global._value);
                    install_react_bridge(global._value);
                } catch (...) {
                    JS_FreeContext(_ctx);
                    JS_FreeRuntime(_runtime);
                    release_handles();
                    throw;
                }
            }

            void release_handles() noexcept {
                while (_reclaim) {
                    std::unique_ptr<handle> dead(std::exchange(_reclaim, _reclaim->_next));
                }
            }

            ~impl() {
                _clicks.clear();
                for (const auto &[id, timer] : _timers)
                    JS_FreeValue(_ctx, timer._callback);
                JS_FreeContext(_ctx);
                JS_FreeRuntime(_runtime);
                release_handles();
            }

            void install_timers(JSValueConst global) {
                js_value perf{_ctx, checked(JS_NewObject(_ctx))};
                register_fn(perf._value, "now", 0, now);
                if (JS_SetPropertyStr(_ctx, global, "performance", JS_DupValue(_ctx, perf._value)) < 0)
                    fail(_ctx);
                register_fn(global, "setTimeout", 2, timeout);
                register_fn(global, "clearTimeout", 1, cancel);
            }

            void install_elt_api(JSValueConst global) {
                js_value api{_ctx, checked(JS_NewObject(_ctx))};
                js_value window{_ctx, checked(JS_NewObject(_ctx))};
                register_fn(window._value, "configure", 4, configure_window);
                if (JS_SetPropertyStr(_ctx, api._value, "window", JS_DupValue(_ctx, window._value)) < 0 ||
                    JS_SetPropertyStr(_ctx, global, "elt", JS_DupValue(_ctx, api._value)) < 0)
                    fail(_ctx);
            }

            void install_react_bridge(JSValueConst global) {
                js_value bridge{_ctx, checked(JS_NewObject(_ctx))};
                register_fn(bridge._value, "create", 1, create);
                register_fn(bridge._value, "move", 3, move);
                register_fn(bridge._value, "remove", 2, remove);
                register_fn(bridge._value, "text", 2, text);
                register_fn(bridge._value, "enabled", 2, enabled);
                register_fn(bridge._value, "reportError", 1, report);
                register_fn(bridge._value, "setProp", 3, set_prop);
                register_fn(bridge._value, "setProps", 2, set_props);
                register_fn(bridge._value, "onClick", 2, on_click);
                register_fn(bridge._value, "beginCommit", 0, begin_commit);
                register_fn(bridge._value, "endCommit", 0, end_commit);
                if (JS_SetPropertyStr(_ctx, bridge._value, "root", wrap(_root)) < 0 ||
                    JS_SetPropertyStr(_ctx, global, "__elateReactHost", JS_DupValue(_ctx, bridge._value)) < 0)
                    fail(_ctx);
            }

            static std::string string(JSContext *ctx, JSValueConst val) {
                size_t len = 0;
                const char *s = JS_ToCStringLen(ctx, &len, val);
                if (!s)
                    throw std::runtime_error("QuickJS string conversion failed");
                auto release = [ctx](const char *ptr) {
                    JS_FreeCString(ctx, ptr);
                };
                const std::unique_ptr<const char, decltype(release)> hold(s, release);
                return std::string(s, len);
            }

            static prop_value convert_prop(JSContext *ctx, const prop_desc &prop, JSValueConst raw_val) {
                switch (prop._kind) {
                    case prop_kind::boolean: {
                        const auto flag = JS_ToBool(ctx, raw_val);
                        if (flag < 0)
                            fail(ctx);
                        return flag != 0;
                    }
                    case prop_kind::integer: {
                        double raw{};
                        if (JS_ToFloat64(ctx, &raw, raw_val) < 0)
                            fail(ctx);
                        const double lo = static_cast<double>(std::numeric_limits<int>::min());
                        const double hi = static_cast<double>(std::numeric_limits<int>::max());
                        if (!std::isfinite(raw) || raw < lo || raw > hi || !prop_in_range(prop, raw))
                            throw std::invalid_argument("integer property out of range");
                        return static_cast<int>(std::round(raw));
                    }
                    case prop_kind::number: {
                        double raw{};
                        if (JS_ToFloat64(ctx, &raw, raw_val) < 0)
                            fail(ctx);
                        if (!std::isfinite(raw) || !prop_in_range(prop, raw))
                            throw std::invalid_argument("numeric property out of range");
                        return raw;
                    }
                    case prop_kind::text:
                        return string(ctx, raw_val);
                    case prop_kind::color:
                        throw std::invalid_argument("color property conversion not yet supported in JS");
                }
                throw std::invalid_argument("unsupported Elate property kind");
            }

            [[noreturn]] static void fail(JSContext *ctx) {
                js_value error{ctx, JS_GetException(ctx)};
                std::string message = string(ctx, error._value);
                if (JS_IsObject(error._value)) {
                    js_value stack{ctx, JS_GetPropertyStr(ctx, error._value, "stack")};
                    if (JS_IsString(stack._value))
                        message += "\n" + string(ctx, stack._value);
                }
                throw std::runtime_error(message);
            }

            JSValue checked(JSValue value) {
                if (JS_IsException(value))
                    fail(_ctx);
                return value;
            }

            void register_fn(JSValueConst object, const char *name, int arity, bridge_op op) {
                auto fn = checked(JS_NewCFunctionMagic(_ctx, bridge_call, name, arity, JS_CFUNC_generic_magic, op));
                if (JS_SetPropertyStr(_ctx, object, name, fn) < 0)
                    fail(_ctx);
            }

            JSValue wrap(node_id id) {
                auto weak = std::make_unique<handle>(handle{_uitree.weak_control(id)});
                js_value object{_ctx, checked(JS_NewObjectClass(_ctx, static_cast<int>(handle_class())))};
                JS_SetOpaque(object._value, weak.release());
                return JS_DupValue(_ctx, object._value);
            }

            node_id read_control(JSValueConst value) {
                const auto *weak = static_cast<handle *>(JS_GetOpaque(value, handle_class()));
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
                while (_reclaim) {
                    std::unique_ptr<handle> dead(std::exchange(_reclaim, _reclaim->_next));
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
                for (const auto child : children)
                    _clicks.erase(child);
            }

            static JSValue bridge_call(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv, int op) {
                auto &self = *static_cast<impl *>(JS_GetContextOpaque(ctx));
                const auto arg = [=](int index) -> JSValueConst {
                    return index < argc ? argv[index] : JS_UNDEFINED;
                };
                try {
                    switch (op) {
                        case create: {
                            const auto name = string(ctx, arg(0));
                            const auto type = self._types._registry.find(name);
                            if (!type)
                                throw std::invalid_argument("unsupported Elate control: " + name);
                            const auto kind = name == "view"     ? node_kind::view
                                              : name == "text"   ? node_kind::text
                                              : name == "button" ? node_kind::button
                                                                 : node_kind::column;
                            const auto id = self._uitree.create(*type, kind);
                            try {
                                return self.wrap(id);
                            } catch (...) {
                                self._uitree.remove(id);
                                throw;
                            }
                        }
                        case move: {
                            const auto parent = self.read_control(arg(0)), child = self.read_control(arg(1));
                            if (child == self._root)
                                throw std::invalid_argument("cannot reparent the host root");
                            std::optional<std::size_t> index;
                            if (!JS_IsUndefined(arg(2))) {
                                const auto before = self.read_control(arg(2));
                                const auto siblings = self.require_node(parent)._children;
                                const auto target = std::find(siblings.begin(), siblings.end(), before);
                                if (target == siblings.end())
                                    throw std::invalid_argument("reference is not a child");
                                if (child == before)
                                    return JS_UNDEFINED;
                                index = static_cast<std::size_t>(target - siblings.begin());
                                if (std::find(siblings.begin(), target, child) != target)
                                    --*index;
                            }
                            if (!self._uitree.insert(parent, child, index))
                                throw std::invalid_argument("invalid child insertion");
                            return JS_UNDEFINED;
                        }
                        case remove: {
                            const auto parent = self.read_control(arg(0));
                            const auto id = self.read_control(arg(1));
                            if (id == self._root || self.require_node(id)._parent != parent)
                                throw std::invalid_argument("control is not a child of the supplied parent");
                            self.remove_subtree(id);
                            return JS_UNDEFINED;
                        }
                        case on_click: {
                            const auto id = self.read_control(arg(0));
                            if (!self._uitree.attached(self._root, id) ||
                                self.require_node(id)._kind != node_kind::button)
                                throw std::invalid_argument("onClick requires an attached button");
                            if (!JS_IsFunction(ctx, arg(1))) {
                                self._clicks.erase(id);
                                return JS_UNDEFINED;
                            }
                            auto callable = std::shared_ptr<js_value>(new js_value{ctx, JS_DupValue(ctx, arg(1))});
                            auto token =
                                self._uitree.control(id)->on<event::ctrl::click>([&self, callable](const auto &) {
                                    js_value result{self._ctx, self.checked(JS_Call(self._ctx, callable->_value,
                                                                                    JS_UNDEFINED, 0, nullptr))};
                                });
                            self._clicks.insert_or_assign(id, std::move(token));
                            return JS_UNDEFINED;
                        }
                        case begin_commit:
                            if (std::exchange(self._committing, true))
                                throw std::logic_error("nested React commit");
                            return JS_NULL;
                        case end_commit:
                            self._committing = false;
                            return JS_UNDEFINED;
                        case set_prop: {
                            const auto id = self.read_control(arg(0));
                            const auto prop_name = string(ctx, arg(1));
                            const auto *prop = self._types._registry.find_prop(self._uitree.type_of(id), prop_name);
                            if (!prop)
                                throw std::invalid_argument("unsupported Elate property: " + prop_name);
                            const auto value = convert_prop(ctx, *prop, arg(2));
                            if (!self._uitree.set_prop(id, prop_name, value))
                                throw std::invalid_argument("stale or foreign Elate control");
                            return JS_UNDEFINED;
                        }
                        case set_props: {
                            const auto id = self.read_control(arg(0));
                            const auto bag = arg(1);
                            if (!JS_IsObject(bag))
                                throw std::invalid_argument("setProps requires an object");
                            const auto type = self._uitree.type_of(id);
                            JSPropertyEnum *props = nullptr;
                            uint32_t count = 0;
                            if (JS_GetOwnPropertyNames(ctx, &props, &count, bag,
                                                       JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0)
                                fail(ctx);
                            prop_enum_guard guard{ctx, props, count};
                            std::vector<std::pair<std::string, prop_value>> pending;
                            pending.reserve(count);
                            for (uint32_t i = 0; i < count; ++i) {
                                js_value key_val{ctx, self.checked(JS_AtomToString(ctx, props[i].atom))};
                                auto prop_name = string(ctx, key_val._value);
                                const auto *prop = self._types._registry.find_prop(type, prop_name);
                                if (!prop)
                                    throw std::invalid_argument("unsupported Elate property: " + prop_name);
                                js_value raw_val{ctx, self.checked(JS_GetProperty(ctx, bag, props[i].atom))};
                                pending.emplace_back(std::move(prop_name), convert_prop(ctx, *prop, raw_val._value));
                            }
                            if (!self._uitree.inspect(id))
                                throw std::invalid_argument("stale or foreign Elate control");
                            for (const auto &[prop_name, value] : pending) {
                                if (!self._uitree.set_prop(id, prop_name, value))
                                    throw std::invalid_argument("stale or foreign Elate control");
                            }
                            return JS_UNDEFINED;
                        }
                        case text: {
                            auto value = string(ctx, arg(1));
                            self._uitree.set_text(self.read_control(arg(0)), std::move(value));
                            return JS_UNDEFINED;
                        }
                        case enabled: {
                            const auto flag = JS_ToBool(ctx, arg(1));
                            if (flag < 0)
                                return JS_EXCEPTION;
                            self._uitree.set_enabled(self.read_control(arg(0)), flag != 0);
                            return JS_UNDEFINED;
                        }
                        case now:
                            return JS_NewFloat64(
                                ctx, std::chrono::duration<double, std::milli>(clock::now() - self._start).count());
                        case timeout: {
                            if (!JS_IsFunction(ctx, arg(0)))
                                throw std::invalid_argument("timer requires a callback");
                            double ms = 0;
                            if (!JS_IsUndefined(arg(1)) && JS_ToFloat64(ctx, &ms, arg(1)) < 0)
                                return JS_EXCEPTION;
                            if (!std::isfinite(ms))
                                ms = 0;
                            ms = std::clamp(ms, 0.0, 2147483647.0);
                            if (self._timer_id == std::numeric_limits<int>::max())
                                throw std::overflow_error("timer ID exhausted");
                            const auto id = ++self._timer_id;
                            const auto due = clock::now() + std::chrono::milliseconds(static_cast<int>(ms));
                            auto it = self._timers.emplace(id, timer{due, JS_UNDEFINED}).first;
                            try {
                                self._schedule.emplace(due, id);
                            } catch (...) {
                                self._timers.erase(it);
                                throw;
                            }
                            it->second._callback = JS_DupValue(ctx, arg(0));
                            return JS_NewInt32(ctx, id);
                        }
                        case cancel: {
                            int id = 0;
                            if (JS_ToInt32(ctx, &id, arg(0)) < 0)
                                return JS_EXCEPTION;
                            if (auto item = self._timers.find(id); item != self._timers.end()) {
                                self._schedule.erase({item->second._due, id});
                                JS_FreeValue(ctx, item->second._callback);
                                self._timers.erase(item);
                            }
                            return JS_UNDEFINED;
                        }
                        case configure_window: {
                            const auto name = string(ctx, arg(1));
                            auto mode = ui::wnd_decor::system;
                            if (name == "custom")
                                mode = ui::wnd_decor::custom;
                            else if (name == "none")
                                mode = ui::wnd_decor::none;
                            else if (name != "system")
                                throw std::invalid_argument("invalid window decorations");
                            auto title = string(ctx, arg(0));
                            if (title.find('\0') != std::string::npos)
                                throw std::invalid_argument("window title contains a NUL");
                            const bool has_w = !JS_IsUndefined(arg(2));
                            const bool has_h = !JS_IsUndefined(arg(3));
                            if (has_w != has_h)
                                throw std::invalid_argument("window width and height must both be specified");
                            elt::szf next_sz = self._window_sealed ? self._window_client_sz : elt::szf{640, 480};
                            if (has_w) {
                                double width{}, height{};
                                if (JS_ToFloat64(ctx, &width, arg(2)) < 0 || JS_ToFloat64(ctx, &height, arg(3)) < 0)
                                    return JS_EXCEPTION;
                                if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || height < 1 ||
                                    width > 16383 || height > 16383)
                                    throw std::invalid_argument("window size must be 1–16383 logical units");
                                next_sz = {static_cast<float>(width), static_cast<float>(height)};
                            }
                            if (self._window_sealed) {
                                if (mode != self._window_decor || next_sz != self._window_client_sz)
                                    throw std::logic_error(
                                        "changing window creation options after opening is not supported");
                                if (title != self._window_title) {
                                    if (self._on_window_title)
                                        self._on_window_title(title);
                                    self._window_title = std::move(title);
                                }
                                return JS_UNDEFINED;
                            }
                            self._window_title = std::move(title);
                            self._window_decor = mode;
                            self._window_client_sz = next_sz;
                            return JS_UNDEFINED;
                        }
                        case report:
                            self._reported_error = string(ctx, arg(0));
                            return JS_UNDEFINED;
                    }
                } catch (const std::exception &error) {
                    return JS_ThrowInternalError(ctx, "%s", error.what());
                } catch (...) {
                    return JS_ThrowInternalError(ctx, "unknown Elate bridge error");
                }
                return JS_ThrowInternalError(ctx, "unknown Elate bridge operation");
            }

            void drain() {
                for (unsigned steps = 0; steps < 10000; ++steps) {
                    if (!_committing)
                        reclaim_candidates();
                    if (!_reported_error.empty())
                        throw std::runtime_error(std::exchange(_reported_error, {}));
                    JSContext *job_ctx = nullptr;
                    const auto job = JS_ExecutePendingJob(_runtime, &job_ctx);
                    if (job < 0)
                        fail(job_ctx);
                    if (job > 0)
                        continue;
                    if (_schedule.empty() || _schedule.begin()->first > clock::now())
                        return;
                    const auto next = _timers.find(_schedule.begin()->second);
                    _schedule.erase(_schedule.begin());
                    js_value callback{_ctx, next->second._callback};
                    _timers.erase(next);
                    js_value result{_ctx, checked(JS_Call(_ctx, callback._value, JS_UNDEFINED, 0, nullptr))};
                }
                throw std::runtime_error("QuickJS task budget exhausted");
            }
    };

    qjs_host::qjs_host() : _impl(std::make_unique<impl>()) {}

    qjs_host::~qjs_host() = default;

    const core::uitree &qjs_host::uitree() const {
        return _impl->_uitree;
    }

    node_id qjs_host::root() const {
        return _impl->_root;
    }

    ui::ctrl_scene &qjs_host::controls() {
        return _impl->_controls;
    }

    void qjs_host::evaluate(std::string_view trusted_script) {
        const std::string source(trusted_script);
        impl::js_value result{_impl->_ctx, _impl->checked(JS_Eval(_impl->_ctx, source.c_str(), source.size(),
                                                                  "elate.js", JS_EVAL_TYPE_GLOBAL))};
        drain_ready_tasks();
    }

    ui::wnd_decor qjs_host::take_window_decor() {
        _impl->_window_sealed = true;
        return _impl->_window_decor;
    }

    std::string_view qjs_host::window_title() const noexcept {
        return _impl->_window_title;
    }

    elt::szf qjs_host::window_client_sz() const noexcept {
        return _impl->_window_client_sz;
    }

    void qjs_host::on_window_title(std::function<void(std::string_view)> callback) {
        _impl->_on_window_title = std::move(callback);
    }

    bool qjs_host::click(node_id id) {
        const auto invoked = _impl->_controls.dispatch_click(id);
        drain_ready_tasks();
        return invoked;
    }

    bool qjs_host::set_live_prop(node_id id, std::string_view name, const core::prop_value &value) {
        if (_impl->_committing || id == _impl->_root || !_impl->_uitree.attached(_impl->_root, id))
            return false;
        if (name == "enabled") {
            const auto *enabled = std::get_if<bool>(&value);
            return enabled && _impl->_uitree.set_enabled(id, *enabled);
        }
        return _impl->_uitree.set_prop(id, name, value);
    }

    void qjs_host::collect_garbage() {
        JS_RunGC(_impl->_runtime);
        if (!_impl->_committing)
            _impl->reclaim_candidates();
    }

    bool qjs_host::committing() const noexcept {
        return _impl->_committing;
    }

    void qjs_host::drain_ready_tasks() {
        _impl->drain();
    }

    std::optional<std::chrono::milliseconds> qjs_host::next_task_delay() const {
        using namespace std::chrono;
        if ((_impl->_reclaim && !_impl->_committing) || JS_IsJobPending(_impl->_runtime) ||
            !_impl->_reported_error.empty())
            return milliseconds::zero();
        if (_impl->_schedule.empty())
            return std::nullopt;
        return std::max(milliseconds::zero(), ceil<milliseconds>(_impl->_schedule.begin()->first - impl::clock::now()));
    }

}  // namespace elt::runtime
