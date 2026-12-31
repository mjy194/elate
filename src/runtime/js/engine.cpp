#include "engine.hpp"

#include <limits>
#include <optional>

namespace elt::js {
    namespace {
        std::optional<std::string> copy_string(JSContext *ctx, JSValueConst val) {
            std::size_t size{};
            const auto *str = JS_ToCStringLen(ctx, &size, val);
            if (!str)
                return {};
            const auto release = [ctx](const char *ptr) {
                JS_FreeCString(ctx, ptr);
            };
            const std::unique_ptr<const char, decltype(release)> hold(str, release);
            return std::string(str, size);
        }

        // Formatting an arbitrary thrown JS object may itself throw. Keep the original
        // diagnostic (or a fallback) and drain the formatting exception separately.
        void clear_exception(JSContext *ctx) noexcept {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }

        [[noreturn]] void throw_error(JSContext *ctx) {
            struct scoped_value {
                    JSContext *_ctx;
                    JSValue _val;

                    ~scoped_value() {
                        JS_FreeValue(_ctx, _val);
                    }
            };

            scoped_value thrown{ctx, JS_GetException(ctx)};
            auto message = copy_string(ctx, thrown._val);
            if (!message) {
                clear_exception(ctx);
                message = "QuickJS exception";
            }
            if (JS_IsObject(thrown._val)) {
                scoped_value stack{ctx, JS_GetPropertyStr(ctx, thrown._val, "stack")};
                if (JS_IsException(stack._val))
                    clear_exception(ctx);
                else if (JS_IsString(stack._val)) {
                    auto detail = copy_string(ctx, stack._val);
                    if (!detail)
                        clear_exception(ctx);
                    else
                        *message += "\n" + *detail;
                }
            }
            throw std::runtime_error(*message);
        }
    }  // namespace

    namespace {
        struct call_guard {
                unsigned &_depth;

                explicit call_guard(unsigned &depth) noexcept : _depth(depth) {
                    ++_depth;
                }

                ~call_guard() {
                    --_depth;
                }
        };
    }  // namespace

    runtime::runtime() : _ptr(JS_NewRuntime()) {
        if (!_ptr)
            throw std::bad_alloc{};
        // React reconciler Fiber commits in unoptimized Debug builds exceed QuickJS's 1 MiB C stack budget.
        // Paired with the 8 MiB executable stack configured for Elate targets on Windows (matching Linux defaults);
        // custom embedders running QuickJS on smaller worker stacks must reserve > 4 MiB on that thread.
        JS_SetMaxStackSize(_ptr, 4U * 1024U * 1024U);
    }

    runtime::~runtime() {
        JS_FreeRuntime(_ptr);
    }

    void runtime::enter_top_level() noexcept {
        if (!_active_calls)
            JS_UpdateStackTop(_ptr);
    }

    void runtime::collect() noexcept {
        JS_RunGC(_ptr);
    }

    bool runtime::has_jobs() const noexcept {
        return JS_IsJobPending(_ptr);
    }

    bool runtime::run_job() {
        enter_top_level();
        const call_guard active(_active_calls);
        JSContext *job_context{};
        const int status = JS_ExecutePendingJob(_ptr, &job_context);
        if (status < 0)
            throw_error(job_context);
        return status > 0;
    }

    context::context(runtime &owner) : _runtime(owner), _ptr(JS_NewContext(owner._ptr)) {
        if (!_ptr)
            throw std::bad_alloc{};
        JS_SetContextOpaque(_ptr, this);
    }

    context::~context() {
        if (_runtime._module_loader == this) {
            _runtime._module_loader = nullptr;
            JS_SetModuleLoaderFunc(_runtime._ptr, nullptr, nullptr, nullptr);
        }
        JS_FreeContext(_ptr);
    }

    JSValueConst context::check(value_view val) const {
        if (val._ctx != _ptr)
            throw std::invalid_argument("value belongs to a different JS context");
        return val._raw;
    }

    value context::adopt(JSValue raw) {
        if (JS_IsException(raw))
            fail();
        return {_ptr, raw};
    }

    void context::fail() {
        if (_native_depth)
            throw pending_exception{};
        throw_error(_ptr);
    }

    value context::global() {
        return adopt(JS_GetGlobalObject(_ptr));
    }

    value context::object() {
        return adopt(JS_NewObject(_ptr));
    }

    value context::undefined() noexcept {
        return {_ptr, JS_UNDEFINED};
    }

    value context::null() noexcept {
        return {_ptr, JS_NULL};
    }

    value context::number(double n) noexcept {
        return {_ptr, JS_NewFloat64(_ptr, n)};
    }

    value context::integer(std::int32_t n) noexcept {
        return {_ptr, JS_NewInt32(_ptr, n)};
    }

    value context::boolean(bool val) noexcept {
        return {_ptr, JS_NewBool(_ptr, val)};
    }

    value context::string(std::string_view text) {
        return adopt(JS_NewStringLen(_ptr, text.data(), text.size()));
    }

    value context::dup(value_view val) {
        return {_ptr, JS_DupValue(_ptr, check(val))};
    }

    value context::get(value_view object, const char *name) {
        return adopt(JS_GetPropertyStr(_ptr, check(object), name));
    }

    void context::set(value_view object, const char *name, value input) {
        const auto target = check(object);
        static_cast<void>(check(input.view()));
        if (JS_SetPropertyStr(_ptr, target, name, input.release()) < 0)
            fail();
    }

    bool context::is_undefined(value_view val) const {
        return JS_IsUndefined(check(val));
    }

    bool context::is_null(value_view val) const {
        return JS_IsNull(check(val));
    }

    bool context::is_object(value_view val) const {
        return JS_IsObject(check(val));
    }

    bool context::is_function(value_view val) const {
        return JS_IsFunction(_ptr, check(val));
    }

    bool context::is_bool(value_view val) const {
        return JS_IsBool(check(val));
    }

    bool context::to_bool(value_view val) {
        const auto result = JS_ToBool(_ptr, check(val));
        if (result < 0)
            fail();
        return result != 0;
    }

    double context::to_double(value_view val) {
        double result{};
        if (JS_ToFloat64(_ptr, &result, check(val)) < 0)
            fail();
        return result;
    }

    std::int32_t context::to_int32(value_view val) {
        std::int32_t result{};
        if (JS_ToInt32(_ptr, &result, check(val)) < 0)
            fail();
        return result;
    }

    std::string context::to_string(value_view val) {
        auto text = copy_string(_ptr, check(val));
        if (!text)
            fail();
        return std::move(*text);
    }

    void context::evaluate(std::string_view source) {
        evaluate_value(source);
    }

    value context::evaluate_value(std::string_view source) {
        _runtime.enter_top_level();
        const call_guard active(_runtime._active_calls);
        // QuickJS requires the byte after the source to be NUL even with an explicit length.
        const std::string terminated(source);
        return adopt(JS_Eval(_ptr, terminated.c_str(), terminated.size(), "elate.js", JS_EVAL_TYPE_GLOBAL));
    }

    void context::check_script(std::string_view source) {
        _runtime.enter_top_level();
        const call_guard active(_runtime._active_calls);
        const std::string terminated(source);
        auto result = adopt(JS_Eval(_ptr, terminated.c_str(), terminated.size(), "generated-bundle.js",
                                    JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY));
    }

    JSModuleDef *context::load_module(JSContext *ctx, const char *name, void *opaque) noexcept {
        const auto *modules = static_cast<context *>(opaque)->_active_mods;
        if (!modules) {
            JS_ThrowReferenceError(ctx, "Module is not in this Elate module graph: %s", name);
            return nullptr;
        }
        const auto source = modules->find(name);
        if (source == modules->end()) {
            JS_ThrowReferenceError(ctx, "Module is not in this Elate module graph: %s", name);
            return nullptr;
        }
        const auto result = JS_Eval(ctx, source->second->c_str(), source->second->size(), name,
                                    JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(result))
            return nullptr;
        auto *module = static_cast<JSModuleDef *>(JS_VALUE_GET_PTR(result));
        JS_FreeValue(ctx, result);  // Loaded module definitions are owned by the QuickJS context.
        return module;
    }

    value context::module_entry(const build::mod_graph &graph, bool compile_only) {
        _runtime.enter_top_level();
        const call_guard active(_runtime._active_calls);
        if (!compile_only && _has_modules)
            throw std::logic_error("A module graph is already installed in this host");
        module_map modules;
        for (const auto &module : graph._mods)
            if (!modules.emplace(module._id, &module._src).second)
                throw std::invalid_argument("Duplicate Elate module");
        const auto entry = modules.find(graph._entry);
        if (entry == modules.end())
            throw std::invalid_argument("Missing Elate entry module");
        if (!compile_only)
            _has_modules = true;

        struct module_loader_guard {
                runtime &_runtime;
                context *_owner;
                context *_previous;
                const module_map *_previous_mods;

                module_loader_guard(runtime &rt, context *owner, const module_map *mods) noexcept
                    : _runtime(rt), _owner(owner), _previous(rt._module_loader), _previous_mods(owner->_active_mods) {
                    _owner->_active_mods = mods;
                    _runtime._module_loader = _owner;
                    JS_SetModuleLoaderFunc(_runtime._ptr, nullptr, context::load_module, _owner);
                }

                ~module_loader_guard() {
                    _owner->_active_mods = _previous_mods;
                    if (_runtime._module_loader == _owner) {
                        _runtime._module_loader = _previous;
                        JS_SetModuleLoaderFunc(_runtime._ptr, nullptr, _previous ? context::load_module : nullptr,
                                               _previous);
                    }
                }
        };

        const module_loader_guard loader(_runtime, this, &modules);
        const auto flags = JS_EVAL_TYPE_MODULE | (compile_only ? JS_EVAL_FLAG_COMPILE_ONLY : 0);
        return adopt(JS_Eval(_ptr, entry->second->c_str(), entry->second->size(), graph._entry.c_str(), flags));
    }

    void context::check_modules(const build::mod_graph &graph) {
        auto result = module_entry(graph, true);
    }

    void context::evaluate_modules(build::mod_graph graph) {
        auto promise = module_entry(graph, false);
        if (JS_PromiseState(_ptr, promise._raw) == JS_PROMISE_REJECTED) {
            JS_Throw(_ptr, JS_PromiseResult(_ptr, promise._raw));
            fail();
        }
        if (JS_PromiseState(_ptr, promise._raw) == JS_PROMISE_PENDING)
            throw std::runtime_error("Asynchronous module initialization is not supported");
    }

    void context::call(value_view fn) {
        _runtime.enter_top_level();
        const call_guard active(_runtime._active_calls);
        auto result = adopt(JS_Call(_ptr, check(fn), JS_UNDEFINED, 0, nullptr));
    }

    void context::call(value_view fn, value_view argument) {
        auto result = invoke(fn, argument);
    }

    value context::invoke(value_view fn, value_view argument) {
        _runtime.enter_top_level();
        const call_guard active(_runtime._active_calls);
        JSValueConst raw_arg = check(argument);
        return adopt(JS_Call(_ptr, check(fn), JS_UNDEFINED, 1, &raw_arg));
    }

    void context::define(value_view object, const char *name, int arity, int op) {
        set(object, name, adopt(JS_NewCFunctionMagic(_ptr, trampoline, name, arity, JS_CFUNC_generic_magic, op)));
    }

    void context::define(value_view object, const char *name, int arity, native_callback callback) {
        if (!callback)
            throw std::invalid_argument("native JS callback cannot be empty");
        if (_callbacks.size() >= static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("too many native JS callbacks");
        const auto op = -static_cast<int>(_callbacks.size()) - 1;
        _callbacks.push_back(std::move(callback));
        try {
            set(object, name, adopt(JS_NewCFunctionMagic(_ptr, trampoline, name, arity, JS_CFUNC_generic_magic, op)));
        } catch (...) {
            _callbacks.pop_back();
            throw;
        }
    }

    void context::define_getter(value_view object, const char *name, native_callback callback) {
        if (!callback)
            throw std::invalid_argument("native JS getter cannot be empty");
        if (_callbacks.size() >= static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::length_error("too many native JS callbacks");
        const auto target = check(object);
        const auto op = -static_cast<int>(_callbacks.size()) - 1;
        _callbacks.push_back(std::move(callback));
        try {
            struct scoped_atom {
                    JSContext *_ctx;
                    JSAtom _atom;

                    ~scoped_atom() {
                        if (_atom != JS_ATOM_NULL)
                            JS_FreeAtom(_ctx, _atom);
                    }
            };

            auto getter = adopt(JS_NewCFunctionMagic(_ptr, trampoline, name, 0, JS_CFUNC_generic_magic, op));
            const scoped_atom atom{_ptr, JS_NewAtom(_ptr, name)};
            if (atom._atom == JS_ATOM_NULL)
                fail();
            const auto result = JS_DefinePropertyGetSet(_ptr, target, atom._atom, getter.release(), JS_UNDEFINED,
                                                        JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE);
            if (result < 0)
                fail();
        } catch (...) {
            _callbacks.pop_back();
            throw;
        }
    }

    JSValue context::trampoline(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv, int op) noexcept {
        auto &self = *static_cast<context *>(JS_GetContextOpaque(ctx));
        const call_guard native(self._native_depth);
        const call_guard active(self._runtime._active_calls);
        try {
            value result = [&] {
                if (op < 0) {
                    const auto index = static_cast<std::size_t>(-op - 1);
                    if (index >= self._callbacks.size())
                        throw std::runtime_error("native JS callback is no longer available");
                    return self._callbacks[index](args(ctx, argc, argv));
                }
                if (!self._dispatch)
                    throw std::logic_error("missing Elate JS dispatcher");
                return self._dispatch(self._host, args(ctx, argc, argv), op);
            }();
            static_cast<void>(self.check(result.view()));
            return result.release();
        } catch (const pending_exception &) {
            return JS_EXCEPTION;
        } catch (const std::bad_alloc &) {
            return JS_ThrowOutOfMemory(ctx);
        } catch (const std::exception &e) {
            return JS_ThrowInternalError(ctx, "%s", e.what());
        } catch (...) {
            return JS_ThrowInternalError(ctx, "unknown Elate bridge error");
        }
    }

    properties context::own_properties(value_view object) {
        return properties(*this, object);
    }

    properties::properties(context &ctx, value_view object) : _context(ctx) {
        if (JS_GetOwnPropertyNames(ctx._ptr, &_props, &_count, ctx.check(object),
                                   JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0)
            ctx.fail();
    }

    properties::~properties() {
        if (_props) {
            for (std::uint32_t i = 0; i < _count; ++i)
                JS_FreeAtom(_context._ptr, _props[i].atom);
            js_free(_context._ptr, _props);
        }
    }

    std::string properties::name(std::size_t index) const {
        const auto text = _context.adopt(JS_AtomToString(_context._ptr, _props[index].atom));
        return _context.to_string(text.view());
    }

    value properties::get(value_view object, std::size_t index) const {
        return _context.adopt(JS_GetProperty(_context._ptr, _context.check(object), _props[index].atom));
    }
}  // namespace elt::js
