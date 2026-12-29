#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        namespace fs = std::filesystem;
        using namespace std::chrono_literals;
        constexpr std::string_view viewer_title = "Elate Viewer";
        constexpr gfx::color initial{42, 112, 71}, after_cancel{131, 60, 143}, after_failure{37, 95, 158},
            recovered{162, 42, 65}, script_fill{24, 63, 76};

        fs::path make_temp_dir() {
            const auto base = fs::temp_directory_path();
            std::random_device rd;
            std::mt19937_64 rng(rd());
            for (int attempt = 0; attempt < 64; ++attempt) {
                const auto candidate = base / ("elate-viewer-open-" + std::to_string(rng()));
                std::error_code error;
                if (fs::create_directory(candidate, error) && !error)
                    return candidate;
            }
            throw std::runtime_error("could not create Viewer test project");
        }

        struct fixture {
                fs::path _dir;
                std::optional<child_process> _child;

                fixture() : _dir(make_temp_dir()) {}

                ~fixture() {
                    _child.reset();
                    std::error_code error;
                    fs::remove_all(_dir, error);
                }

                void write(std::string_view name, std::string_view data) const {
                    const auto path = _dir / name;
                    auto temporary = path;
                    temporary += ".save";
                    std::ofstream file(temporary, std::ios::binary);
                    file << data;
                    file.close();
                    if (!file)
                        throw std::runtime_error("could not save Viewer test fixture");
                    fs::rename(temporary, path);
                }

                void launch(const char *viewer) {
                    _child.emplace(fs::path(viewer), _dir / "01-app.jsx");
                }
        };

        void wait_for(const auto &ready, const char *error) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            do {
                if (ready())
                    return;
                std::this_thread::sleep_for(20ms);
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error(error);
        }

        void see(gfx::color color, const char *error) {
            wait_for(
                [&] {
                    return pixel(viewer_title, 200, 175, color);
                },
                error);
        }

        std::string jsx(std::string_view color) {
            return "<column style={{backgroundColor:\"" + std::string(color) +
                   "\",height:250}}><text>Preview</text></column>";
        }
    }  // namespace

    int run_viewer_open(const char *viewer) {
        try {
            fixture project;
            project.write("01-app.jsx", R"(
                import { render, Window } from 'elate/react';
                import { Leaf } from './leaf.jsx';
                render(<Window width={390} height={300}><Leaf/></Window>);
            )");
            const auto save_leaf = [&](std::string_view color) {
                project.write("leaf.jsx", "export function Leaf(){return " + jsx(color) + ";}");
            };
            save_leaf("#2a7047");
            project.write("02-broken.js", "const broken = ;");
            project.write("03-broken.jsx", "render(<column);");
            project.write("04-good.js", R"(
                elt.window.configure('Plain JS', 'none', 390, 300);
                const host = globalThis.__elateReactHost;
                const node = host.create('column');
                host.applyStyle(node, '', { backgroundColor: '#183f4c', height: 250 }, {});
                host.move(host.root, node);
            )");
            dpi_override dpi;
            dpi.set_dpi(96);
            project.launch(viewer);
            wait_for(
                [&] {
                    return viewable(viewer_title);
                },
                "Viewer was not mapped");
            see(initial, "initial JSX did not mount");
            const auto open = [&](std::string_view filename) {
                open_file_dialog(viewer_title, filename.empty() ? fs::path{} : project._dir / filename);
            };

            open({});
            save_leaf("#833c8f");
            see(after_cancel, "cancelling Open stopped watching the JSX dependency");

            open("02-broken.js");
            see(after_cancel, "failed ordinary JS Open discarded the prior preview");
            save_leaf("#255f9e");
            see(after_failure, "failed ordinary JS Open stopped watching the JSX dependency");

            open("03-broken.jsx");
            see(after_failure, "failed JSX Open discarded the prior preview");
            project.write("03-broken.jsx",
                          "import {render,Window} from 'elate/react';"
                          "render(<Window width={390} height={300}>" +
                              jsx("#a22a41") + "</Window>);");
            see(recovered, "fixing opened JSX did not mount the replacement");

            open("04-good.js");
            see(script_fill, "valid ordinary JS did not replace the JSX preview");
            project.write("03-broken.jsx", "import {render} from 'elate/react';render(" + jsx("#a36b25") + ");");
            std::this_thread::sleep_for(600ms);
            if (!pixel(viewer_title, 200, 175, script_fill))
                throw std::runtime_error("successful ordinary JS Open left the old JSX watcher active");
            close(viewer_title);
            const int status = project._child->wait_exit();
            project._child.reset();
            if (status != 0)
                throw std::runtime_error("Viewer did not close normally");
            return 0;
        } catch (const std::exception &error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}  // namespace elt::test::desktop
