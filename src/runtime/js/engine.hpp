#pragma once

// Private Elate embedding layer. Only this directory uses the QuickJS C API.
#include <quickjs.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <elt/build/bundle.hpp>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace elt::js {
    class context;
    class value;
    class args;
    class properties;
    template <class t>
    class native_class;

    // A borrow is valid only while its owner (or the native call's arguments) lives.
    class value_view {
        private:
            friend class context;
            friend class value;
            friend class args;
            friend class properties;
            template <class t>
            friend class native_class;

            value_view(JSContext *ctx, JSValueConst raw) noexcept : _ctx(ctx), _raw(raw) {}

            JSContext *_ctx;
            JSValueConst _raw;
    };

    // An owned QuickJS reference; must be destroyed before its context.
    class value {
        public:
            value(value &&other) noexcept : _ctx(std::exchange(other._ctx, nullptr)), _raw(other._raw) {}

            value &operator=(value &&other) noexcept {
                if (this != &other) {
                    reset();
                    _ctx = std::exchange(other._ctx, nullptr);
                    _raw = other._raw;
                }
                return *this;
            }

            value(const value &) = delete;
            value &operator=(const value &) = delete;

            ~value() {
                reset();
            }

            value_view view() const & noexcept {
                return {_ctx, _raw};
            }

            value_view view() const && = delete;

        private:
            friend class context;

            value(JSContext *ctx, JSValue raw) noexcept : _ctx(ctx), _raw(raw) {}

            void reset() noexcept {
                if (_ctx) {
                    JS_FreeValue(_ctx, _raw);
                    _ctx = nullptr;
                }
            }

            JSValue release() noexcept {
                _ctx = nullptr;
                return _raw;
            }

            JSContext *_ctx;
            JSValue _raw;
    };

    class runtime {
        public:
            runtime();
            ~runtime();
            runtime(const runtime &) = delete;
            runtime &operator=(const runtime &) = delete;
            void collect() noexcept;
            bool has_jobs() const noexcept;
            bool run_job();  // At the host event-loop boundary.

        private:
            friend class context;
            template <class t>
            friend class native_class;
            void enter_top_level() noexcept;
            JSRuntime *_ptr;
            unsigned _active_calls{};
            context *_module_loader{};
    };

    class args {
        public:
            value_view operator[](int index) const noexcept {
                return {_ctx, index >= 0 && index < _count ? _values[index] : JS_UNDEFINED};
            }

        private:
            friend class context;

            args(JSContext *ctx, int count, JSValueConst *values) noexcept
                : _ctx(ctx), _count(count), _values(values) {}

            JSContext *_ctx;
            int _count;
            JSValueConst *_values;
    };

    class properties {
        public:
            ~properties();
            properties(const properties &) = delete;
            properties &operator=(const properties &) = delete;

            std::size_t size() const noexcept {
                return _count;
            }

            std::string name(std::size_t index) const;
            value get(value_view object, std::size_t index) const;

        private:
            friend class context;
            properties(context &ctx, value_view object);
            context &_context;
            JSPropertyEnum *_props{};
            std::uint32_t _count{};
    };

    class context {
        public:
            using native_callback = std::function<value(args)>;
            explicit context(runtime &owner);
            ~context();
            context(const context &) = delete;
            context &operator=(const context &) = delete;

            value global();
            value object();
            value undefined() noexcept;
            value null() noexcept;
            value number(double n) noexcept;
            value integer(std::int32_t n) noexcept;
            value boolean(bool value) noexcept;
            value string(std::string_view text);

            value dup(value_view val);
            value get(value_view object, const char *name);
            void set(value_view object, const char *name, value input);  // Consumes input even on failure.
            properties own_properties(value_view object);
            bool is_undefined(value_view val) const;
            bool is_null(value_view val) const;
            bool is_object(value_view val) const;
            bool is_function(value_view val) const;
            bool is_bool(value_view val) const;
            bool to_bool(value_view val);
            double to_double(value_view val);
            std::int32_t to_int32(value_view val);
            std::string to_string(value_view val);

            void evaluate(std::string_view source);
            value evaluate_value(std::string_view source);
            void evaluate_modules(build::mod_graph graph);
            // Parse and compile without executing user code. The module resolver only sees graph contents.
            void check_script(std::string_view source);
            void check_modules(const build::mod_graph &graph);
            void call(value_view fn);
            void call(value_view fn, value_view argument);
            value invoke(value_view fn, value_view argument);

            // One dispatcher per context; QuickJS's magic integer identifies the operation.
            template <auto dispatch, class host_t>
            void bind(host_t &host) noexcept {
                _host = &host;
                _dispatch = [](void *ptr, args input, int op) {
                    return (static_cast<host_t *>(ptr)->*dispatch)(input, op);
                };
            }

            void define(value_view object, const char *name, int arity, int op);
            void define(value_view object, const char *name, int arity, native_callback callback);
            void define_getter(value_view object, const char *name, native_callback callback);

        private:
            friend class properties;
            template <class t>
            friend class native_class;

            struct pending_exception {};

            using module_map = std::map<std::string_view, const std::string *, std::less<>>;

            value module_entry(const build::mod_graph &graph, bool compile_only);
            static JSModuleDef *load_module(JSContext *ctx, const char *name, void *opaque) noexcept;
            static JSValue trampoline(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv, int op) noexcept;
            [[noreturn]] void fail();
            value adopt(JSValue raw);
            JSValueConst check(value_view val) const;
            runtime &_runtime;
            JSContext *_ptr;
            void *_host{};
            value (*_dispatch)(void *, args, int){};
            std::deque<native_callback> _callbacks;
            unsigned _native_depth{};
            const module_map *_active_mods{};
            bool _has_modules{};
    };

    // The payload owns no engine references. A custom handoff can defer native mutation
    // until the host reaches a safe point, including when the engine tears down.
    template <class t>
    class native_class {
        public:
            explicit native_class(runtime &rt, const char *name) : _runtime(rt) {
                const JSClassDef def{name, finalize, nullptr, nullptr, nullptr};
                if (JS_NewClass(rt._ptr, id(), &def) < 0)
                    throw std::bad_alloc{};
            }

            native_class(const native_class &) = delete;
            native_class &operator=(const native_class &) = delete;

            value make(context &ctx, std::unique_ptr<t> payload) const {
                require_runtime(ctx);
                auto obj = ctx.adopt(JS_NewObjectClass(ctx._ptr, static_cast<int>(id())));
                JS_SetOpaque(ctx.check(obj.view()), payload.release());
                return obj;
            }

            t *get(context &ctx, value_view obj) const {
                require_runtime(ctx);
                return static_cast<t *>(JS_GetOpaque(ctx.check(obj), id()));
            }

        private:
            void require_runtime(const context &ctx) const {
                if (JS_GetRuntime(ctx._ptr) != _runtime._ptr)
                    throw std::invalid_argument("native class belongs to a different JS runtime");
            }

            static JSClassID id() noexcept {
                static const auto result = [] {
                    JSClassID next{};
                    JS_NewClassID(&next);
                    return next;
                }();
                return result;
            }

            static void finalize(JSRuntime *, JSValue val) noexcept {
                if (auto *payload = static_cast<t *>(JS_GetOpaque(val, id())))
                    t::finalize(std::unique_ptr<t>(payload));
            }

            runtime &_runtime;
    };
}  // namespace elt::js
