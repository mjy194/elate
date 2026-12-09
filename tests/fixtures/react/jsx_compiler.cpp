#include <chrono>
#include <elt/runtime/react_host.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "jsx_builder.hpp"
#include "suite.hpp"

namespace {
    namespace fs = std::filesystem;
    using namespace std::chrono_literals;

    void check(bool pass, std::string_view error) {
        if (!pass)
            throw std::runtime_error(std::string(error));
    }

    struct project {
            fs::path _directory;

            ~project() {
                std::error_code error;
                fs::remove_all(_directory, error);
            }
    };

    void write(const fs::path &path, std::string_view contents) {
        std::ofstream file(path, std::ios::binary);
        file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        check(static_cast<bool>(file), "could not write JSX fixture");
    }

    elt::viewer::jsx_result next(elt::viewer::jsx_builder &builder) {
        const auto deadline = std::chrono::steady_clock::now() + 7s;
        while (std::chrono::steady_clock::now() < deadline) {
            if (auto result = builder.poll())
                return std::move(*result);
            std::this_thread::sleep_for(25ms);
        }
        throw std::runtime_error("no JSX compiler update");
    }

    void inspect(const elt::viewer::jsx_result &bundle, std::string_view expected) {
        check(bundle._bundle, bundle._message);
        elt::runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate(bundle._message);
        for (const auto &node : preview.inspection_tree()) {
            if (!node._source || !node._native)
                continue;
            const auto &location = *node._source;
            const auto *document = preview.inspection_source(location._file);
            const auto *state = preview.uitree().inspect(*node._native);
            if (document && document->_path == "Leaf.jsx" && state && state->_text == expected) {
                const auto line = document->line(location._line);
                check(location._column > 0 &&
                          line.substr(static_cast<std::size_t>(location._column - 1)).starts_with("<text>"),
                      "wrong inspected JSX line or column");
                return;
            }
        }
        throw std::runtime_error("compiled JSX did not mount with its source position");
    }

    void check_empty(const fs::path &entry, bool should_commit) {
        write(entry, should_commit ? "import {render} from 'elate/react'; render(null);"
                                   : "import {render} from 'elate/react'; globalThis.entryIsReady = true;");
        elt::viewer::jsx_builder builder(entry);
        const auto bundle = next(builder);
        check(bundle._bundle, bundle._message);
        elt::runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate(bundle._message);
        check(preview.has_inspection_tree() == should_commit, "could not distinguish empty render from no render");
    }
}  // namespace

int elt::test::run_jsx_compiler() {
    try {
        const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
        project fixture{fs::temp_directory_path() / ("elate-compiler-" + std::to_string(id))};
        check(fs::create_directory(fixture._directory), "could not create the test project");
        const auto entry = fixture._directory / fs::path(u8"App 文件.jsx");
        const auto leaf = fixture._directory / "Leaf.jsx";
        write(entry, "import {render} from 'elate/react'; import {Leaf} from './Leaf.jsx'; render(<Leaf/>);");
        {
            elt::viewer::jsx_builder builder(entry);
            const auto missing = next(builder);
            check(!missing._bundle && missing._message.find("Leaf.jsx") != std::string::npos,
                  "unresolved relative import was not reported");
            write(leaf, "export function Leaf() { return <text>first</text>; }");
            inspect(next(builder), "first");
            write(leaf, "export function Leaf() { return <text>broken; }");
            const auto invalid = next(builder);
            check(!invalid._bundle && invalid._message.find("Leaf.jsx") != std::string::npos,
                  "relative syntax error was not reported");
            write(leaf, "export function Leaf() { return <text>second</text>; }");
            inspect(next(builder), "second");
            builder.rebuild();
            inspect(next(builder), "second");
        }
        check_empty(entry, false);
        check_empty(entry, true);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
