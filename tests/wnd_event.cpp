#include <elt/ui/event/wnd.hpp>

#include "suite.hpp"

using elt::ui::wnd_event;
namespace wnd_ev = elt::ui::event::wnd;

static_assert(std::variant_size_v<wnd_event> == 11);

int elt::test::run_wnd_event() {
    wnd_event notification = wnd_ev::close_req{};
    if (!std::holds_alternative<wnd_ev::close_req>(notification))
        return 1;

    notification = wnd_ev::ptr{wnd_ev::ptr_phase::up, {12.5f, 24.0f}, wnd_ev::btn::left};
    const auto *ptr = std::get_if<wnd_ev::ptr>(&notification);
    if (!ptr || ptr->_phase != wnd_ev::ptr_phase::up || ptr->_btn != wnd_ev::btn::left || ptr->_pos._x != 12.5f ||
        ptr->_pos._y != 24.0f)
        return 2;

    using namespace elt::core::input;
    notification = wnd_ev::key{{key_code::tab, key_phase::down, {._shift = true}, false}};
    if (const auto *key = std::get_if<wnd_ev::key>(&notification);
        !key || !key->_input._mods._shift || key->_input._code != key_code::tab)
        return 3;

    notification = wnd_ev::wheel{{17.5f, 23.0f}, -0.5f};
    if (const auto *wheel = std::get_if<wnd_ev::wheel>(&notification);
        !wheel || wheel->_pos != elt::ptf{17.5f, 23.0f} || wheel->_steps != -0.5f)
        return 4;

    notification = wnd_ev::ptr_leave{};
    if (!std::holds_alternative<wnd_ev::ptr_leave>(notification) || std::holds_alternative<wnd_ev::ptr>(notification))
        return 5;

    notification = wnd_ev::screen_pick{wnd_ev::pick_status::selected, 0x123456};
    if (const auto *picked = std::get_if<wnd_ev::screen_pick>(&notification);
        !picked || picked->_status != wnd_ev::pick_status::selected || picked->_rgb != 0x123456)
        return 7;

    notification = wnd_ev::closed{};
    return std::holds_alternative<wnd_ev::closed>(notification) ? 0 : 6;
}
