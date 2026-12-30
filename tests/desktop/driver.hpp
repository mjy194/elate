#pragma once

#include <elt/gfx/painter.hpp>
#include <elt/wnd.hpp>
#include <filesystem>
#include <memory>
#include <string_view>

namespace elt::test::desktop {

    // Native test injection only. No handles are exposed by the application API.
    void verify_decor(std::string_view title, ui::wnd_decor);
    void button(std::string_view title, bool down, int x, int y);
    void key(std::string_view title, core::input::key_code, bool down, bool repeat = false);
    void damage(std::string_view title);
    void resize(std::string_view title, int width, int height);
    void close(std::string_view title);
    bool viewable(std::string_view title);
    bool pixel(std::string_view title, int x, int y, gfx::color expected);
    void open_file_dialog(std::string_view owner_title, const std::filesystem::path &path);

    class child_process {
        public:
            child_process(const std::filesystem::path &executable, const std::filesystem::path &argument);
            ~child_process();
            child_process(const child_process &) = delete;
            child_process &operator=(const child_process &) = delete;

            int wait_exit();

        private:
            struct state;
            std::unique_ptr<state> _state;
    };

    enum class mouse_button {
        left,
        right,
    };

    class color_swatch_target {
        public:
            color_swatch_target(elt::rect outer, gfx::color outer_color, elt::rect inner, gfx::color inner_color);
            ~color_swatch_target();
            color_swatch_target(const color_swatch_target &) = delete;
            color_swatch_target &operator=(const color_swatch_target &) = delete;

            void click(int x, int y, mouse_button button);
            void press_escape();
            bool input_captured() const;
            bool click_leaked();
            void verify_fail_closed(wnd &window);
            bool capture_released() const;
            bool received_click();

        private:
            struct state;
            std::unique_ptr<state> _state;
    };

    class dpi_override {
        public:
            dpi_override();
            ~dpi_override();
            dpi_override(const dpi_override &) = delete;
            dpi_override &operator=(const dpi_override &) = delete;

            bool active() const noexcept;
            void set_dpi(int dpi);

        private:
            struct state;
            std::unique_ptr<state> _state;
    };

}  // namespace elt::test::desktop
