#include <elt/build/bundle.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>

#ifdef _WIN32
// clang-format off: Shell API declarations need Windows types first.
#include <windows.h>
#include <shellapi.h>
// clang-format on
#endif

namespace {
    namespace fs = std::filesystem;

    int report(const std::vector<elt::jsx::diag> &errors) {
        for (const auto &error : errors) {
            std::cerr << error._file;
            if (error._pos._line)
                std::cerr << ':' << error._pos._line << ':' << error._pos._col;
            std::cerr << ": " << error._msg << '\n';
        }
        return 1;
    }

    void check_output(const fs::path &out, const std::vector<fs::path> &inputs) {
        const auto canonical = fs::weakly_canonical(fs::absolute(out));
        for (const auto &input : inputs) {
            std::error_code error;
            const auto source = fs::weakly_canonical(input, error);
            if ((!error && source == canonical) || fs::equivalent(input, out, error))
                throw std::invalid_argument("Output path coincides with a project input");
        }
    }

    int build(std::span<const fs::path> args) {
        if (args.size() < 4 || args[0] != "build" || args[2] != "-o" ||
            (args.size() != 4 && (args.size() != 6 || args[4] != "--root"))) {
            std::cerr << "Usage: elt build <entry.jsx> -o <output.js> [--root <directory>]\n";
            return 2;
        }
        const auto &entry = args[1];
        const auto &out = args[3];
        const auto root = args.size() == 6 ? args[5] : fs::path{};
        if (out.extension() != ".js")
            throw std::invalid_argument("Expected a .js output path");
        auto project = elt::build::load_proj(entry, root);
        if (!project)
            return report(project._errs);
        // Inputs include watched candidates: creating a higher-priority resolution
        // at this output path would also change the next build's source graph.
        check_output(out, project._inputs);
        auto result = elt::build::bundle(project._graph);
        if (!result)
            return report(result._errs);
        std::error_code error;
        auto temporary = out;
        temporary += ".elt-build-tmp";
        // Refuse to disturb any existing artifact or symlink at the staging path.
        if (!fs::create_directory(temporary))
            throw std::runtime_error("Output staging directory already exists");
        const auto staged = temporary / "output";
        try {
            std::ofstream file(staged, std::ios::binary | std::ios::out);
            file.write(result._js.data(), static_cast<std::streamsize>(result._js.size()));
            file.close();
            if (!file)
                throw std::runtime_error("Could not write output staging file");
            check_output(out, project._inputs);
#ifdef _WIN32
            if (!MoveFileExW(staged.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING))
                throw std::runtime_error("Could not replace the output file");
#else
            fs::rename(staged, out);
#endif
        } catch (...) {
            fs::remove(staged, error);
            fs::remove(temporary, error);
            throw;
        }
        fs::remove(temporary, error);
        return 0;
    }

    template <class char_t>
    int run(int argc, char_t **argv) {
        try {
            std::vector<fs::path> args;
            for (int i = 1; i < argc; ++i)
                args.emplace_back(argv[i]);
            return build(args);
        } catch (const std::exception &error) {
            std::cerr << "elt build: " << error.what() << '\n';
            return 1;
        }
    }
}  // namespace

int main(int argc, char **argv) {
#ifdef _WIN32
    static_cast<void>(argc);
    static_cast<void>(argv);
    int count{};
    const auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::unique_ptr<void, decltype(&LocalFree)> storage(args, LocalFree);
    if (!args) {
        std::cerr << "elt: could not read the command line\n";
        return 2;
    }
    return run(count, args);
#else
    return run(argc, argv);
#endif
}
