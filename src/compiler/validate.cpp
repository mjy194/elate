#include "validate.hpp"

#include <quickjs.h>

#include <cstddef>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace elt::compiler {
    namespace {
        using module_map = std::map<std::string_view, const std::string *, std::less<>>;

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

        class validator_session {
            public:
                validator_session() : _rt(JS_NewRuntime()) {
                    if (!_rt)
                        throw std::bad_alloc{};
                    JS_SetMaxStackSize(_rt, 4U * 1024U * 1024U);
                    _ctx = JS_NewContext(_rt);
                    if (!_ctx) {
                        JS_FreeRuntime(_rt);
                        throw std::bad_alloc{};
                    }
                    JS_UpdateStackTop(_rt);
                }

                ~validator_session() {
                    JS_SetModuleLoaderFunc(_rt, nullptr, nullptr, nullptr);
                    JS_FreeContext(_ctx);
                    JS_FreeRuntime(_rt);
                }

                validator_session(const validator_session &) = delete;
                validator_session &operator=(const validator_session &) = delete;

                JSRuntime *runtime() const noexcept {
                    return _rt;
                }

                JSContext *context() const noexcept {
                    return _ctx;
                }

            private:
                JSRuntime *_rt{};
                JSContext *_ctx{};
        };

        JSModuleDef *load_module(JSContext *ctx, const char *name, void *opaque) noexcept {
            const auto &modules = *static_cast<const module_map *>(opaque);
            const auto source = modules.find(name);
            if (source == modules.end()) {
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
    }  // namespace

    void check_script(std::string_view source) {
        const validator_session session;
        // QuickJS requires the byte after the source to be NUL even with an explicit length.
        const std::string terminated(source);
        const auto result = JS_Eval(session.context(), terminated.c_str(), terminated.size(), "generated-bundle.js",
                                    JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(result))
            throw_error(session.context());
        JS_FreeValue(session.context(), result);
    }

    void check_modules(const build::mod_graph &graph) {
        module_map modules;
        for (const auto &module : graph._mods)
            if (!modules.emplace(module._id, &module._src).second)
                throw std::invalid_argument("Duplicate Elate module");
        const auto entry = modules.find(graph._entry);
        if (entry == modules.end())
            throw std::invalid_argument("Missing Elate entry module");

        const validator_session session;
        JS_SetModuleLoaderFunc(session.runtime(), nullptr, load_module, &modules);
        const auto result = JS_Eval(session.context(), entry->second->c_str(), entry->second->size(),
                                    graph._entry.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(result))
            throw_error(session.context());
        JS_FreeValue(session.context(), result);
    }
}  // namespace elt::compiler
