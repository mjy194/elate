#include "jsx_builder.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
#endif

#include "jsx_tool_path.hpp"

namespace elt::viewer {
    namespace {
        namespace fs = std::filesystem;
        constexpr std::streamoff bundle_limit = 16 * 1024 * 1024;
        using native_string = fs::path::string_type;
        using native_view = std::basic_string_view<fs::path::value_type>;

#ifdef _WIN32
        native_string environment_value(const wchar_t *name) {
            const auto size = GetEnvironmentVariableW(name, nullptr, 0);
            if (!size)
                return {};
            native_string value(size, L'\0');
            const auto n = GetEnvironmentVariableW(name, value.data(), size);
            if (n >= size)
                return {};
            value.resize(n);
            return value;
        }

        constexpr auto node_variable = L"ELATE_VIEWER_NODE";
        constexpr auto dev_root_variable = L"ELATE_VIEWER_DEV_ROOT";
        constexpr auto opts_variable = L"NODE_OPTIONS";
        constexpr auto path_variable = L"PATH";
        constexpr auto path_delimiter = L';';
        constexpr auto node_filename = L"node.exe";
#else
        native_string environment_value(const char *name) {
            const auto *value = std::getenv(name);
            return value ? native_string(value) : native_string{};
        }

        constexpr auto node_variable = "ELATE_VIEWER_NODE";
        constexpr auto dev_root_variable = "ELATE_VIEWER_DEV_ROOT";
        constexpr auto opts_variable = "NODE_OPTIONS";
        constexpr auto path_variable = "PATH";
        constexpr auto path_delimiter = ':';
        constexpr auto node_filename = "node";
#endif

        bool executable(const fs::path &path) {
            if (!path.is_absolute() || !fs::is_regular_file(path))
                return false;
#ifdef _WIN32
            return _wcsicmp(path.extension().c_str(), L".exe") == 0;
#else
            return ::access(path.c_str(), X_OK) == 0;
#endif
        }

        fs::path node_path() {
            if (const fs::path configured{environment_value(node_variable)}; !configured.empty()) {
                if (!executable(configured))
                    throw std::runtime_error("ELATE_VIEWER_NODE must be the absolute path to Node.js");
                return configured;
            }
            const auto paths = environment_value(path_variable);
            native_view remaining(paths);
            while (!remaining.empty()) {
                const auto stop = remaining.find(path_delimiter);
                auto part = remaining.substr(0, stop);
                if (part.size() >= 2 && part.front() == '"' && part.back() == '"')
                    part = part.substr(1, part.size() - 2);
                if (const fs::path base{part}; base.is_absolute()) {
                    const auto node = base / node_filename;
                    if (executable(node))
                        return node;
                }
                if (stop == native_view::npos)
                    break;
                remaining.remove_prefix(stop + 1);
            }
            throw std::runtime_error("Opening JSX requires Node.js on PATH or ELATE_VIEWER_NODE");
        }

        fs::path helper_path() {
            fs::path root{environment_value(dev_root_variable)};
            if (root.empty())
                root = fs::path{jsx_dev_root};
            const auto helper = root / "tools" / "eltviewer" / "jsx_watch.mjs";
            if (!helper.is_absolute() || !fs::is_regular_file(helper))
                throw std::runtime_error(
                    "JSX helper unavailable; set ELATE_VIEWER_DEV_ROOT to the trusted Elate checkout");
            return helper;
        }

        fs::path make_channel() {
#ifdef _WIN32
            std::random_device random;
            for (int attempt = 0; attempt != 16; ++attempt) {
                const auto name = "elate-jsx-" + std::to_string(random()) + "-" + std::to_string(random());
                auto path = fs::temp_directory_path() / name;
                if (fs::create_directory(path))
                    return path;
            }
#else
            auto name = (fs::temp_directory_path() / "elate-jsx-XXXXXX").native();
            if (const auto *dir = ::mkdtemp(name.data()))
                return fs::path(dir);
#endif
            throw std::runtime_error("Could not create the private JSX result directory");
        }

#ifdef _WIN32
        // Microsoft argv escaping, including spaces, quotes, and backslashes before a quote.
        std::wstring quote_arg(std::wstring_view arg) {
            std::wstring quoted{L"\""};
            std::size_t slashes = 0;
            for (const auto ch : arg) {
                if (ch == L'\\') {
                    ++slashes;
                    continue;
                }
                quoted.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                slashes = 0;
                quoted += ch;
            }
            quoted.append(slashes * 2, L'\\');
            return quoted + L'"';
        }
#endif
    }  // namespace

    struct jsx_builder::impl {
            fs::path _channel;
            std::uint64_t _sequence{};
            bool _exited{}, _last_error{};
#ifdef _WIN32
            HANDLE _process{}, _job{};
#else
            pid_t _pid{-1};
#endif

            ~impl() {
#ifdef _WIN32
                if (_job)
                    CloseHandle(_job);  // Kills Node and its esbuild subprocess.
                if (_process) {
                    TerminateProcess(_process, 1);
                    CloseHandle(_process);
                }
#else
                if (_pid > 0) {
                    const auto pid = _pid;
                    ::kill(-pid, SIGKILL);  // Only the dedicated builder process group.
                    if (::waitpid(pid, nullptr, WNOHANG) == 0) {
                        const auto reap = [pid] {
                            while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
                        };
                        try {
                            std::thread(reap).detach();
                        } catch (const std::system_error &) {
                            reap();  // The process was already sent SIGKILL.
                        }
                    }
                }
#endif
                if (!_channel.empty()) {
                    std::error_code error;
                    fs::remove_all(_channel, error);
                }
            }

            void launch(const fs::path &source) {
                const auto node = node_path();
                const auto helper = helper_path();
                if (!environment_value(opts_variable).empty())
                    throw std::runtime_error("Unset NODE_OPTIONS before opening JSX in the Viewer");
                _channel = make_channel();
                const std::array args{node.native(), helper.native(), fs::absolute(source).native(), _channel.native()};
#ifdef _WIN32
                std::wstring command;
                for (const auto &arg : args) {
                    if (!command.empty())
                        command += L' ';
                    command += quote_arg(arg);
                }
                _job = CreateJobObjectW(nullptr, nullptr);
                if (!_job)
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Create JSX job");
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
                limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                if (!SetInformationJobObject(_job, JobObjectExtendedLimitInformation, &limit, sizeof(limit)))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                            "Protect JSX job");
                STARTUPINFOW info{};
                info.cb = sizeof(info);
                PROCESS_INFORMATION child{};
                if (!CreateProcessW(node.c_str(), command.data(), nullptr, nullptr, FALSE,
                                    CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &info, &child))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                            "Start JSX builder");
                _process = child.hProcess;
                if (!AssignProcessToJobObject(_job, _process)) {
                    const auto error = GetLastError();
                    CloseHandle(child.hThread);
                    throw std::system_error(static_cast<int>(error), std::system_category(),
                                            "Attach JSX builder to job");
                }
                const auto resumed = ResumeThread(child.hThread);
                const auto error = GetLastError();
                CloseHandle(child.hThread);
                if (resumed == static_cast<DWORD>(-1))
                    throw std::system_error(static_cast<int>(error), std::system_category(), "Start JSX builder");
#else
                std::array<char *, 5> argv{};
                for (std::size_t i = 0; i != args.size(); ++i)
                    argv[i] = const_cast<char *>(args[i].c_str());
                posix_spawnattr_t attributes;
                auto error = posix_spawnattr_init(&attributes);
                if (error)
                    throw std::system_error(error, std::generic_category(), "Prepare JSX builder");
                error = posix_spawnattr_setpgroup(&attributes, 0);
                if (!error)
                    error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
                if (!error)
                    error = posix_spawn(&_pid, node.c_str(), nullptr, &attributes, argv.data(), environ);
                posix_spawnattr_destroy(&attributes);
                if (error) {
                    _pid = -1;
                    throw std::system_error(error, std::generic_category(), "Start JSX builder");
                }
#endif
            }

            std::optional<jsx_result> read_result() {
                std::ifstream file(_channel / "result", std::ios::binary | std::ios::ate);
                if (!file)
                    return std::nullopt;
                const auto size = file.tellg();
                file.seekg(0);
                std::array<char, 64> header{};
                if (!file.getline(header.data(), static_cast<std::streamsize>(header.size())))
                    return std::nullopt;
                const std::string_view line{header.data()};
                const auto split = line.find(' ');
                if (split == line.npos)
                    return std::nullopt;
                std::uint64_t sequence{};
                const auto [end, error] = std::from_chars(line.data(), line.data() + split, sequence);
                if (error != std::errc{} || end != line.data() + split || sequence <= _sequence)
                    return std::nullopt;
                const auto type = line.substr(split + 1);
                const auto start = file.tellg();
                const auto count = size - start;
                if ((type != "bundle" && type != "error") || start < 0 || count < 0 || count > bundle_limit) {
                    _sequence = sequence;
                    _last_error = true;
                    return jsx_result{false, "Invalid JSX builder result"};
                }
                std::string body(static_cast<std::size_t>(count), '\0');
                if (count && !file.read(body.data(), count))
                    return std::nullopt;
                _sequence = sequence;
                _last_error = type == "error";
                return jsx_result{!_last_error, std::move(body)};
            }

            std::optional<jsx_result> poll() {
                if (_exited)
                    return std::nullopt;
                if (auto current = read_result())
                    return current;
#ifdef _WIN32
                if (WaitForSingleObject(_process, 0) != WAIT_OBJECT_0)
                    return std::nullopt;
                if (_job) {
                    CloseHandle(_job);
                    _job = nullptr;
                }
#else
                const auto result = ::waitpid(_pid, nullptr, WNOHANG);
                if (result == 0 || (result < 0 && errno == EINTR))
                    return std::nullopt;
                _pid = -1;
#endif
                _exited = true;
                // A startup failure can publish its diagnostic just before the child exits.
                if (auto current = read_result())
                    return current;
                if (_last_error)
                    return std::nullopt;
                return jsx_result{false, "JSX builder stopped; press F5 to restart"};
            }
    };

    jsx_builder::jsx_builder(const fs::path &source) : _impl(std::make_unique<impl>()) {
        _impl->launch(source);
    }

    jsx_builder::~jsx_builder() = default;

    std::optional<jsx_result> jsx_builder::poll() {
        return _impl->poll();
    }

    bool jsx_builder::active() const {
        return !_impl->_exited;
    }

    void jsx_builder::rebuild() {
        std::ofstream request(_impl->_channel / "rebuild");
        if (!request)
            throw std::runtime_error("Could not request JSX rebuild");
    }

    bool is_jsx_source(const fs::path &path) {
        auto ext = path.extension().native();
        for (auto &ch : ext)
            if (ch >= 'A' && ch <= 'Z')
                ch += 'a' - 'A';
        return ext == fs::path(".jsx").native();
    }
}  // namespace elt::viewer
