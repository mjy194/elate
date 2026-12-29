#pragma once

#include <algorithm>
#include <array>
#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/ui/wnd_types.hpp>
#include <optional>

namespace elt::ui {
    enum class wnd_action { close, minimize, maximize_restore };

    class frame {
        public:
            frame(int width, int height, int scale32, ui::wnd_caps caps, bool maximized)
                : _width(width),
                  _height(height),
                  _bar(std::max(20, scale32)),
                  _edge(std::max(3, _bar / 8)),
                  _caps(caps),
                  _maximized(maximized) {}

            int content_top() const noexcept {
                return _bar;
            }

            std::optional<ui::wnd_action> action_at(int x, int y) const {
                for (const auto &[r, action] : buttons())
                    if (r.contains({x, y}))
                        return action;
                return {};
            }

            ui::wnd_hit hit(int x, int y) const {
                using ui::wnd_hit;
                if (!elt::rect{0, 0, _width, _height}.contains({x, y}) || action_at(x, y))
                    return wnd_hit::client;
                if (_caps._resize && !_maximized) {
                    const bool left = x < _edge, right = x >= _width - _edge;
                    const bool top = y < _edge, bottom = y >= _height - _edge;
                    if (top)
                        return left ? wnd_hit::top_left : right ? wnd_hit::top_right : wnd_hit::top;
                    if (bottom)
                        return left ? wnd_hit::bottom_left : right ? wnd_hit::bottom_right : wnd_hit::bottom;
                    if (left)
                        return wnd_hit::left;
                    if (right)
                        return wnd_hit::right;
                }
                return _caps._move && y < _bar ? wnd_hit::drag : wnd_hit::client;
            }

            void paint(gfx::painter &target, std::string_view title, std::optional<ui::wnd_action> pressed) const {
                using ui::wnd_action;
                const int bottom = std::min(_bar, _height);
                if (_width <= 0 || bottom <= 0)
                    return;
                const gfx::font_desc font{std::max(1, (_bar * 14 + 16) / 32)};
                target.fill({0, 0, _width, bottom}, {29, 38, 56});
                int title_end = _width;
                for (const auto &[r, action] : buttons()) {
                    if (r.width() <= 0)
                        continue;
                    title_end = std::min(title_end, r._left);
                    target.fill(r, pressed != action             ? gfx::color{42, 52, 71}
                                   : action == wnd_action::close ? gfx::color{157, 46, 55}
                                                                 : gfx::color{62, 78, 104});
                    target.text_centered(r,
                                         action == wnd_action::close      ? "X"
                                         : action == wnd_action::minimize ? "_"
                                         : _maximized                     ? "[]"
                                                                          : "[ ]",
                                         {255, 255, 255}, font);
                }
                if (title_end > 0)
                    target.text_centered({0, 0, title_end, bottom}, title, {255, 255, 255}, font);
            }

        private:
            struct frame_btn {
                    elt::rect _rect;
                    ui::wnd_action _action;
            };

            auto buttons() const -> std::array<frame_btn, 3> {
                using ui::wnd_action;
                int right = std::max(0, _width);
                const auto make = [&](wnd_action action, bool visible) {
                    const auto left = std::max(0, right - (visible ? _bar : 0));
                    const frame_btn button{{left, 0, right, std::min(_bar, _height)}, action};
                    right = left;
                    return button;
                };
                return {make(wnd_action::close, true), make(wnd_action::maximize_restore, _caps._maximize),
                        make(wnd_action::minimize, _caps._minimize)};
            }

            int _width, _height, _bar, _edge;
            ui::wnd_caps _caps;
            bool _maximized;
    };
}  // namespace elt::ui
