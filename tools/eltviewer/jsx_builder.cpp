#include "jsx_builder.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#include "compiler/abi.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace elt::viewer {
    namespace {
        namespace fs = std::filesystem;
        constexpr std::size_t result_limit = 16 * 1024 * 1024;

        fs::path compiler_dir() {
#ifdef _WIN32
            std::wstring path(32768, L'\0');
            const auto count =
                GetEnvironmentVariableW(L"ELATE_VIEWER_COMPILER_DIR", path.data(), static_cast<DWORD>(path.size()));
            if (count >= path.size())
                throw std::runtime_error("ELATE_VIEWER_COMPILER_DIR is too long");
            if (count) {
                path.resize(count);
                return path;
            }
            const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (!size || size == path.size())
                throw std::runtime_error("Cannot locate eltviewer");
            path.resize(size);
            return fs::path(path).parent_path() / "jsx-compiler";
#else
            if (const auto *path = std::getenv("ELATE_VIEWER_COMPILER_DIR"); path && *path)
                return path;
            return fs::read_symlink("/proc/self/exe").parent_path() / "jsx-compiler";
#endif
        }

        std::string utf8_path(const fs::path &path) {
            const auto encoded = path.u8string();
            return std::string(reinterpret_cast<const char *>(encoded.data()), encoded.size());
        }

        class compiler_api {
            public:
                explicit compiler_api(const fs::path &directory) : _renderer(directory / "renderer") {
#ifdef _WIN32
                    const auto path = directory / "elate_jsx_compiler.dll";
#else
                    const auto path = directory / "libelate_jsx_compiler.so";
#endif
                    if (!directory.is_absolute())
                        throw std::runtime_error("ELATE_VIEWER_COMPILER_DIR must be an absolute path");
                    if (!fs::is_regular_file(path) || !fs::is_regular_file(_renderer / "react_adapter.js"))
                        throw std::runtime_error(
                            "JSX compiler pack missing. Install it beside eltviewer as jsx-compiler"
                            " or set ELATE_VIEWER_COMPILER_DIR. JS bundles still open without it.");
#ifdef _WIN32
                    _library = LoadLibraryExW(path.c_str(), nullptr,
                                              LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
                    if (!_library)
                        throw std::runtime_error("Could not load the JSX compiler DLL (Win32 error " +
                                                 std::to_string(GetLastError()) + ")");
#else
                    _library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
                    if (!_library)
                        throw std::runtime_error(dlerror());
#endif
                    try {
                        if (symbol<decltype(&elt_compiler_abi)>("elt_compiler_abi")() != ELT_COMPILER_ABI)
                            throw std::runtime_error("JSX compiler pack ABI does not match this Viewer");
                        _create = symbol<decltype(_create)>("elt_compiler_create");
                        _watch = symbol<decltype(_watch)>("elt_compiler_watch");
                        _rebuild = symbol<decltype(_rebuild)>("elt_compiler_rebuild");
                        _take = symbol<decltype(_take)>("elt_compiler_take");
                        _destroy = symbol<decltype(_destroy)>("elt_compiler_destroy");
                        _free = symbol<decltype(_free)>("elt_compiler_free");
                    } catch (const std::exception &e) {
                        _incompatible = e.what();
                    }
                }

                // Keep Go's runtime loaded for the process lifetime, including after the last context.
                fs::path _renderer;
                std::string _incompatible;
                decltype(&elt_compiler_create) _create{};
                decltype(&elt_compiler_watch) _watch{};
                decltype(&elt_compiler_rebuild) _rebuild{};
                decltype(&elt_compiler_take) _take{};
                decltype(&elt_compiler_destroy) _destroy{};
                decltype(&elt_compiler_free) _free{};

            private:
                template <typename function>
                function symbol(const char *name) {
#ifdef _WIN32
                    const auto result = GetProcAddress(_library, name);
#else
                    const auto result = dlsym(_library, name);
#endif
                    if (!result)
                        throw std::runtime_error(std::string("Invalid JSX compiler pack: missing ") + name);
                    return reinterpret_cast<function>(result);
                }
#ifdef _WIN32
                HMODULE _library{};
#else
                void *_library{};
#endif
        };

        const compiler_api &installed_compiler() {
            // Load only on the first JSX use; a missing pack can be installed and retried with F5.
            // The process-lifetime handle also outlives any worker finishing shutdown.
            static const auto *compiler = new compiler_api(compiler_dir().lexically_normal());
            if (!compiler->_incompatible.empty())
                throw std::runtime_error(compiler->_incompatible);
            return *compiler;
        }

        struct compiler_buffer {
                const compiler_api &_api;
                elt_compiler_buffer _raw{};

                ~compiler_buffer() {
                    _api._free(&_raw);
                }

                std::string read(std::string_view fallback = {}) const {
                    if (!_raw.data || !_raw.length)
                        return std::string(fallback);
                    if (_raw.length > result_limit)
                        throw std::runtime_error("Invalid JSX compiler result size");
                    return std::string(_raw.data, _raw.length);
                }
        };

        struct compiler_context {
                const compiler_api &_api;
                elt_compiler _id{};

                ~compiler_context() {
                    if (_id)
                        _api._destroy(_id);
                }
        };
    }  // namespace

    struct jsx_builder::impl {
            std::mutex _mutex;
            std::condition_variable _wake;
            std::optional<jsx_result> _latest;
            bool _stop{}, _rebuild{}, _running = true;

            void run(const fs::path &source) {
                try {
                    const auto &api = installed_compiler();
                    compiler_context context{api};
                    compiler_buffer diagnostic{api};
                    auto input = utf8_path(source);
                    auto renderer = utf8_path(api._renderer);
                    if (api._create(input.data(), input.size(), renderer.data(), renderer.size(), &context._id,
                                    &diagnostic._raw) != ELT_COMPILER_OK ||
                        !context._id)
                        throw std::runtime_error(diagnostic.read("Could not create JSX compiler context"));
                    {
                        std::lock_guard lock(_mutex);
                        if (_stop)
                            return;
                    }
                    api._free(&diagnostic._raw);
                    if (api._watch(context._id, &diagnostic._raw) != ELT_COMPILER_OK)
                        throw std::runtime_error(diagnostic.read("Could not watch JSX dependencies"));

                    using namespace std::chrono_literals;
                    while (true) {
                        std::unique_lock lock(_mutex);
                        if (_stop)
                            break;
                        const auto request = std::exchange(_rebuild, false);
                        lock.unlock();
                        if (request && api._rebuild(context._id) != ELT_COMPILER_OK)
                            throw std::runtime_error("Could not request JSX rebuild");
                        compiler_buffer buffer{api};
                        int kind{};
                        const auto status = api._take(context._id, &kind, &buffer._raw);
                        if (status != ELT_COMPILER_OK && status != ELT_COMPILER_EMPTY)
                            throw std::runtime_error(buffer.read("Could not receive JSX compiler result"));
                        std::optional<jsx_result> update;
                        if (status == ELT_COMPILER_OK) {
                            if (kind != ELT_COMPILER_BUNDLE && kind != ELT_COMPILER_DIAGNOSTIC)
                                throw std::runtime_error("Invalid JSX compiler result");
                            update.emplace(jsx_result{kind == ELT_COMPILER_BUNDLE, buffer.read()});
                        }
                        lock.lock();
                        if (update && !_stop && !_rebuild)
                            _latest = std::move(update);
                        _wake.wait_for(lock, 30ms, [this] {
                            return _stop || _rebuild;
                        });
                    }
                } catch (const std::exception &e) {
                    std::lock_guard lock(_mutex);
                    if (!_stop)
                        _latest = jsx_result{false, e.what()};
                }
                std::lock_guard lock(_mutex);
                _running = false;
            }
    };

    jsx_builder::jsx_builder(const fs::path &source) : _impl(std::make_shared<impl>()) {
        // The worker owns only shared state and its absolute entry, never a Viewer or HWND.
        // A selection change signals cancellation without waiting for Go while drawing.
        std::thread([owner = _impl, path = fs::absolute(source)] {
            owner->run(path);
        }).detach();
    }

    jsx_builder::~jsx_builder() {
        std::lock_guard lock(_impl->_mutex);
        _impl->_stop = true;
        _impl->_wake.notify_one();
    }

    std::optional<jsx_result> jsx_builder::poll() {
        std::lock_guard lock(_impl->_mutex);
        return std::exchange(_impl->_latest, std::nullopt);
    }

    bool jsx_builder::active() const {
        std::lock_guard lock(_impl->_mutex);
        return _impl->_running;
    }

    bool jsx_builder::needs_poll() const {
        std::lock_guard lock(_impl->_mutex);
        return _impl->_running || _impl->_latest.has_value();
    }

    void jsx_builder::rebuild() {
        std::lock_guard lock(_impl->_mutex);
        _impl->_latest.reset();
        _impl->_rebuild = true;
        _impl->_wake.notify_one();
    }

    bool is_jsx_source(const fs::path &path) {
        auto ext = path.extension().native();
        for (auto &ch : ext)
            if (ch >= 'A' && ch <= 'Z')
                ch += 'a' - 'A';
        return ext == fs::path(".jsx").native();
    }
}  // namespace elt::viewer
