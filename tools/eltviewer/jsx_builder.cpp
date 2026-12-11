#include "jsx_builder.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace elt::viewer {
    namespace {
        namespace fs = std::filesystem;

        struct stamp {
                std::uintmax_t _size{};
                fs::file_time_type _modified{};
                bool _exists{};

                bool operator==(const stamp &) const = default;
        };

        stamp sample(const fs::path &path) {
            std::error_code error;
            if (!fs::is_regular_file(path, error))
                return {};
            const auto modified = fs::last_write_time(path, error);
            if (error)
                return {};
            const auto size = fs::file_size(path, error);
            if (error)
                return {};
            return {size, modified, true};
        }

        using snapshot = std::vector<std::pair<fs::path, stamp>>;

        snapshot collect(const std::vector<fs::path> &inputs) {
            snapshot result;
            for (const auto &input : inputs)
                result.emplace_back(input, sample(input));
            return result;
        }

        bool changed(const snapshot &inputs) {
            for (const auto &[path, old] : inputs)
                if (sample(path) != old)
                    return true;
            return false;
        }

        std::string diagnostic(const std::vector<jsx::diag> &errors) {
            std::string result;
            for (const auto &error : errors) {
                if (!result.empty())
                    result += '\n';
                result += error._file;
                if (error._pos._line)
                    result += ':' + std::to_string(error._pos._line) + ':' + std::to_string(error._pos._col);
                result += ": " + error._msg;
            }
            return result;
        }
    }  // namespace

    struct jsx_builder::impl {
            std::mutex _mutex;
            std::condition_variable _wake;
            std::optional<jsx_result> _latest;
            bool _stop{}, _rebuild = true, _running = true;

            void run(const fs::path &source) {
                try {
                    using namespace std::chrono_literals;
                    auto inputs = collect({source});
                    while (true) {
                        bool requested;
                        {
                            std::unique_lock lock(_mutex);
                            _wake.wait_for(lock, 125ms, [this] {
                                return _stop || _rebuild;
                            });
                            if (_stop)
                                break;
                            requested = std::exchange(_rebuild, false);
                        }
                        if (!requested && !changed(inputs))
                            continue;
                        // Compare against the exact snapshot that will become the next poll baseline.
                        // Newly discovered paths (including missing candidates) need a second pass:
                        // otherwise their newer stamps could hide a save that raced their first read.
                        for (auto &[path, version] : inputs)
                            version = sample(path);
                        auto result = build::load_proj(source);
                        auto next_inputs = collect(result._inputs.empty() ? std::vector{source} : result._inputs);
                        const bool stale = inputs != next_inputs;
                        inputs = std::move(next_inputs);
                        std::lock_guard lock(_mutex);
                        if (_stop)
                            break;
                        if (stale) {
                            _rebuild = true;
                            continue;
                        }
                        if (!_rebuild) {
                            if (result)
                                _latest = jsx_result{std::move(result._graph), {}};
                            else
                                _latest = jsx_result{{}, diagnostic(result._errs)};
                        }
                    }
                } catch (const std::exception &e) {
                    std::lock_guard lock(_mutex);
                    if (!_stop)
                        _latest = jsx_result{{}, e.what()};
                }
                std::lock_guard lock(_mutex);
                _running = false;
            }
    };

    jsx_builder::jsx_builder(const fs::path &source) : _impl(std::make_shared<impl>()) {
        // No C++ UI or owning frontend pointers are passed to the worker.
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
