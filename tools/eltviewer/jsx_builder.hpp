#pragma once

#include <elt/build/bundle.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace elt::viewer {
    struct jsx_result {
            std::optional<build::mod_graph> _graph;
            std::string _msg;
    };

    // The compiler runs on a Viewer worker. poll() only reads completed in-memory results.
    class jsx_builder {
        public:
            explicit jsx_builder(const std::filesystem::path &source);
            ~jsx_builder();
            jsx_builder(const jsx_builder &) = delete;
            jsx_builder &operator=(const jsx_builder &) = delete;

            std::optional<jsx_result> poll();
            bool active() const;
            bool needs_poll() const;
            void rebuild();

        private:
            struct impl;
            std::shared_ptr<impl> _impl;
    };

    bool is_jsx_source(const std::filesystem::path &path);
}  // namespace elt::viewer
