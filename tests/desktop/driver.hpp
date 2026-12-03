#pragma once

#include <elt/gfx/painter.hpp>
#include <elt/ui/wnd.hpp>
#include <string_view>

namespace elt::test::desktop {

    // Native test injection only. No handles are exposed by the application API.
    void verify_decor(std::string_view title, ui::wnd_decor);
    void button(std::string_view title, bool down, int x, int y);
    void key(std::string_view title, core::input::key_code, bool down, bool repeat = false);
    void damage(std::string_view title);
    void resize(std::string_view title, int width, int height);
    void close(std::string_view title);
    bool pixel(std::string_view title, int x, int y, gfx::color expected);

}  // namespace elt::test::desktop
