#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace elt::viewer {
    struct jsx_result {
            bool _bundle;
            std::string _message;
    };

    // The compiler runs in a separate process. poll() only reads completed snapshots.
    class jsx_builder {
        public:
            explicit jsx_builder(const std::filesystem::path &source);
            ~jsx_builder();
            jsx_builder(const jsx_builder &) = delete;
            jsx_builder &operator=(const jsx_builder &) = delete;

            std::optional<jsx_result> poll();
            bool active() const;
            void rebuild();

        private:
            struct impl;
            std::unique_ptr<impl> _impl;
    };

    bool is_jsx_source(const std::filesystem::path &path);
}  // namespace elt::viewer
