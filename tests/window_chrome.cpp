#include <elt/ui/window_chrome.hpp>
#include <stdexcept>

using namespace elt;

void require(bool condition) {
    if (!condition)
        throw std::logic_error("window chrome test failed");
}

int main() {
    require(ui::wnd_config{}._decorations == ui::wnd_decor::custom);
    using ui::wnd_action;
    using ui::wnd_hit;
    const ui::window_chrome all(340, 235, 32, {true, true, true, true}, false);
    require(all.action_at(330, 10) == wnd_action::close);
    require(all.action_at(298, 10) == wnd_action::maximize_restore);
    require(all.action_at(266, 10) == wnd_action::minimize);
    require(all.hit(330, 10) == wnd_hit::client);
    require(all.hit(100, 10) == wnd_hit::drag);
    require(all.hit(0, 0) == wnd_hit::top_left);
    require(all.hit(339, 234) == wnd_hit::bottom_right);
    require(all.hit(100, 40) == wnd_hit::client);
    require(all.content_top() == 32);
    const ui::window_chrome tiled(340, 235, 32, {}, false);
    require(tiled.action_at(330, 10) == wnd_action::close);
    require(!tiled.action_at(298, 10));
    require(tiled.hit(100, 10) == wnd_hit::client);
    const ui::window_chrome maximized(340, 235, 32, {true, true, true, true}, true);
    require(maximized.hit(0, 0) == wnd_hit::drag);
    require(maximized.hit(339, 234) == wnd_hit::client);
}
