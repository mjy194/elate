#include <chrono>
#include <elt/runtime/react_host.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

#ifdef __linux__
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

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
        check(bundle._graph.has_value(), bundle._msg);
        elt::runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate_modules(*bundle._graph);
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

    void check_native_graph(const fs::path &dir) {
        constexpr std::string_view unchanged = "  // untouched\nexport const x = a < b && /<foo>/u.test(s);\n  ";
        const auto plain = elt::jsx::xform(unchanged, "plain.js");
        check(plain && plain._js == unchanged, "non-JSX code changed");
        constexpr std::string_view source = "const mark='😀'; const view=<>text <box x={a < b ? <Leaf/> : null}/></>;";
        const auto converted = elt::jsx::xform(source, "Page.jsx");
        check(converted && converted._elems.size() == 3 &&
                  converted._elems.front()._col == std::u16string_view(u"const mark='😀'; const view=").size() + 1,
              "nested expression/fragment or UTF-16 source position failed");
        const auto mismatch = elt::jsx::xform("<row><text/></column>", "Page.jsx");
        check(!mismatch && mismatch._js.empty(), "mismatched JSX tag compiled");

        const auto bad_import = dir / "Missing.jsx";
        write(bad_import, "const view = <column/>;\nimport miss from './missing.js';");
        const auto missing = elt::build::load_proj(bad_import);
        check(!missing && !missing._errs.empty() && missing._errs.front()._pos._line == 2,
              "missing import did not report the original source line");

        const auto app = dir / "Graph.jsx";
        write(app,
              "import {render} from 'elate/react'; import {value,go} from './CycleA.js';"
              "go(); render(<text>{String(value)}</text>);");
        write(dir / "CycleA.js",
              "import {step} from './CycleB.js'; export let value=2;"
              "export function go(){step();} export function inc(){++value;}");
        write(dir / "CycleB.js", "import {inc} from './CycleA.js'; export function step(){inc();}");
        const auto snapshot = elt::build::load_proj(app);
        const auto first = elt::build::bundle(app);
        check(snapshot && first, "could not build the cyclic project");
        check(first._js.starts_with("(function("), "expected a standard JavaScript bundle");
        fs::remove(app);
        fs::remove(dir / "CycleA.js");
        fs::remove(dir / "CycleB.js");
        const auto second = elt::build::bundle(snapshot._graph);
        check(second && first._js == second._js, "snapshot and path bundle output differ");
        auto bad = snapshot._graph;
        bad._mods.push_back(bad._mods.back());
        check(!elt::build::bundle(bad), "duplicate graph id was accepted");
        elt::runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate(first._js);
        bool found = false;
        for (const auto &n : preview.inspection_tree())
            if (n._native)
                if (const auto *state = preview.uitree().inspect(*n._native); state && state->_text == "3")
                    found = true;
        check(found, "cyclic modules did not observe live ESM bindings from a source-free bundle");

        elt::runtime::react_host legacy;
        legacy.evaluate("globalThis.legacyBundleBoot = 19;");
        legacy.evaluate("if (legacyBundleBoot !== 19) throw Error('legacy script failed');");
    }

#ifdef __linux__
    void check_save_during_first_read(const fs::path &dir) {
        const auto leaf = dir / "RaceLeaf.js";
        const auto entry = dir / "RaceEntry.jsx";
        write(entry, "import {value} from './RaceLeaf.js'; import './RaceTail.js'; globalThis.value=value;");
        write(leaf, "export const value='before-save';");
        // Leave time after the first dependency is read, while an ordinary next module is parsed.
        std::string tail;
        tail.reserve(400000);
        for (int i = 0; i < 50000; ++i)
            tail += "void 0;\n";
        write(dir / "RaceTail.js", tail);

        struct read_watch {
                int _fd = inotify_init1(IN_CLOEXEC);

                ~read_watch() {
                    if (_fd >= 0)
                        close(_fd);
                }
        } watch;

        check(watch._fd >= 0 && inotify_add_watch(watch._fd, leaf.c_str(), IN_CLOSE_NOWRITE) >= 0,
              "could not watch first module read");
        elt::viewer::jsx_builder builder(entry);
        pollfd ready{watch._fd, POLLIN, 0};
        check(poll(&ready, 1, 5000) == 1 && (ready.revents & POLLIN), "first module read was not observed");
        // Saving after the first read used to pair old JS with the new file stamp.
        write(leaf, "export const value='after-first-read';");
        const auto is_new = [](const auto &result) {
            check(result._graph.has_value(), result._msg);
            for (const auto &m : result._graph->_mods)
                if (m._id.ends_with("/RaceLeaf.js"))
                    return m._src.find("after-first-read") != std::string::npos;
            throw std::runtime_error("missing watched leaf module");
        };
        // A sufficiently delayed save may arrive after the first result; either way it
        // must be seen without asking the user to reload manually.
        check(is_new(next(builder)) || is_new(next(builder)), "first-save edit did not trigger another generation");
    }
#endif

    void check_empty(const fs::path &entry, bool should_commit) {
        write(entry, should_commit ? "import {render} from 'elate/react'; render(null);"
                                   : "import {render} from 'elate/react'; globalThis.entryIsReady = true;");
        elt::viewer::jsx_builder builder(entry);
        const auto bundle = next(builder);
        check(bundle._graph.has_value(), bundle._msg);
        elt::runtime::react_host preview;
        preview.enable_inspection();
        preview.evaluate_modules(*bundle._graph);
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
            check(!missing._graph && missing._msg.find("Leaf.jsx") != std::string::npos,
                  "unresolved relative import was not reported");
            write(leaf, "export function Leaf() { return <text>first</text>; }");
            inspect(next(builder), "first");
            write(leaf, "export function Leaf() { return <text>broken; }");
            const auto invalid = next(builder);
            check(!invalid._graph && invalid._msg.find("Leaf.jsx") != std::string::npos,
                  "relative syntax error was not reported");
            write(leaf, "export function Leaf() { return <text>second</text>; }");
            inspect(next(builder), "second");
            builder.rebuild();
            inspect(next(builder), "second");
        }
        check_empty(entry, false);
        check_empty(entry, true);
        check_native_graph(fixture._directory);
#ifdef __linux__
        check_save_during_first_read(fixture._directory);
#endif
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
