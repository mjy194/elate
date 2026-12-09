#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
// clang-format off: Shell API declarations need Windows types first.
#include <windows.h>
#include <shellapi.h>
// clang-format on
#endif

#include "viewer.hpp"

namespace {
    std::filesystem::path bundle_argument(const char *arg) {
#ifdef _WIN32
        static_cast<void>(arg);  // Narrow argv is not guaranteed to represent a Unicode path on Windows.
        int count = 0;
        const auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        const std::unique_ptr<void, decltype(&LocalFree)> storage(args, LocalFree);
        if (!args || count != 2)
            throw std::invalid_argument("Cannot read the input path");
        return std::filesystem::path(args[1]);
#else
        return std::filesystem::path(arg);
#endif
    }
}  // namespace

int main(int argc, char **argv) {
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) == "--help")) {
        std::cout << "Usage: eltviewer [trusted-entry.jsx | trusted-bundle.js]\n";
        return argc > 2 ? 2 : 0;
    }
    try {
        return elt::viewer::run(argc == 2 ? bundle_argument(argv[1]) : std::filesystem::path{});
    } catch (const std::exception &error) {
        std::cerr << "eltviewer: " << error.what() << '\n';
        return 1;
    }
}
