#include "viewer.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <elt/runtime/desktop.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/layout/column.hpp>
#include <elt/ui/layout/tiles.hpp>
#include <elt/wnd.hpp>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "color_tool.inc"
#include "file_dialog.hpp"
#include "jsx_builder.hpp"
#include "sample_guard.hpp"
#include "source_text.hpp"
#include "ui_root.hpp"

namespace elt::viewer {
    namespace {
        namespace ev = ui::event::wnd;
        using core::node_id;
        using core::input::key_code;
        constexpr int workbar = 44, bar = 31, row_h = 24, footer_h = 24, crumbs_h = 0, tabs_h = 35, style_row_h = 24;
        constexpr gfx::color chrome{243, 242, 254}, panel{255, 255, 255}, raised{237, 237, 249}, line{196, 197, 215},
            ink{26, 27, 35}, muted{67, 70, 85}, cyan{0, 101, 145}, accent{0, 55, 176}, choice{201, 230, 255},
            paper{255, 255, 255}, lilac{92, 25, 0}, green{21, 128, 61}, amber{180, 83, 9}, error{186, 26, 26},
            dot{196, 197, 215}, changed{255, 241, 212}, margin_box{249, 204, 157}, padding_box{195, 208, 139},
            content_box{140, 182, 192}, outline{116, 118, 134}, on_choice{0, 70, 102};
        constexpr std::array<int, 4> widths{390, 540, 720, 0};
        constexpr std::array<std::string_view, 4> width_labels{"390px", "540px", "720px", "自适应"};
        constexpr std::array<float, 5> dpis{1, 1.25f, 1.5f, 2, 3};
        constexpr std::array<std::string_view, 5> dpi_labels{"1x (96)", "1.25x (120)", "1.5x (144)", "2x (192)",
                                                             "3x (288)"};
        constexpr gfx::font_desc small{11}, regular{12}, label{12, gfx::font_weight::bold},
            title{15, gfx::font_weight::bold}, code{11, gfx::font_weight::normal, gfx::font_family::code};
        constexpr int card_gutter = 24, card_radius = 6, tree_indent = 13, stack_width = 1024;
        constexpr int device_padding = 12, device_code_line = 16, device_code_advance = 7;
        constexpr gfx::color tag_dimensions{204, 215, 239};
        enum class pane { styles, computed };

        constexpr gfx::font_desc brand_font{15, gfx::font_weight::semibold, gfx::font_family::headline},
            preset_label{11, gfx::font_weight::medium, gfx::font_family::label};

        // The UI thread publishes this after laying out the actual React drag view.
        // Synchronous platform hit tests only consult the last committed geometry.
        struct titlebar_layout {
                elt::rect _drag{};
                elt::szf _client_sz{};
                float _ui_scale{1.0f};
        };

        struct device_header {
                std::string _title, _file_label;
                std::vector<std::string> _badge_lines;
                int _width{-1}, _title_width{}, _height{};
                float _scale{}, _ui_scale{};
                std::size_t _dpi{};
                bool _stacked{};
        };

        std::string scale_text(float scale) {
            std::string text = std::to_string(scale);
            while (text.size() > 1 && text.back() == '0')
                text.pop_back();
            if (!text.empty() && text.back() == '.')
                text.pop_back();
            return text;
        }

        ui::wnd_hit workbench_hit(const ui::wnd &window, elt::ptf pos, const titlebar_layout &header) {
            const auto size = window.client_sz();
            constexpr float edge = 4;
            const bool left = pos._x < edge, right = pos._x >= size._w - edge;
            const bool top = pos._y < edge, bottom = pos._y >= size._h - edge;
            if (top)
                return left ? ui::wnd_hit::top_left : right ? ui::wnd_hit::top_right : ui::wnd_hit::top;
            if (bottom)
                return left ? ui::wnd_hit::bottom_left : right ? ui::wnd_hit::bottom_right : ui::wnd_hit::bottom;
            if (left)
                return ui::wnd_hit::left;
            if (right)
                return ui::wnd_hit::right;
            // The blank center of the titlebar is the drag region. Inputs remain client area.
            if (header._client_sz == size && header._ui_scale == window.ui_scale() &&
                header._drag.contains(window.to_ui(pos)))
                return ui::wnd_hit::drag;
            return ui::wnd_hit::client;
        }

        elt::rect inset(elt::rect area, int x, int y) {
            return {area._left + x, area._top + y, area._right - x, area._bottom - y};
        }

        void caption(gfx::painter &p, elt::rect box, std::string_view text, gfx::color color = ink,
                     gfx::font_desc font = regular, gfx::text_align align = gfx::text_align::left) {
            if (!box.empty()) {
                const gfx::clip_guard clip(p, box);
                p.draw_text(box, text, color, align, font);
            }
        }

        int round_inset(elt::rect box, int radius, int y) {
            const int r = std::clamp(radius, 0, std::min(box.width(), box.height()) / 2);
            const int edge = std::min(y - box._top, box._bottom - 1 - y);
            if (edge >= r)
                return 0;
            const double dy = r - edge - 0.5;
            return r - static_cast<int>(std::sqrt(static_cast<double>(r) * r - dy * dy) + 0.5);
        }

        template <class callback_t>
        void round_bands(elt::rect box, int radius, callback_t draw) {
            if (box.empty())
                return;
            const auto band = [&](int top, int bottom, int pad) {
                if (top < bottom)
                    draw(elt::rect{box._left + pad, top, box._right - pad, bottom});
            };
            const int r = std::clamp(radius, 0, std::min(box.width(), box.height()) / 2);
            int y = 0;
            while (y < r) {
                const int pad = round_inset(box, r, box._top + y);
                int next = y + 1;
                while (next < r && round_inset(box, r, box._top + next) == pad)
                    ++next;
                band(box._top + y, box._top + next, pad);
                band(box._bottom - next, box._bottom - y, pad);
                y = next;
            }
            band(box._top + r, box._bottom - r, 0);
        }

        void outline_box(gfx::painter &p, elt::rect box, int radius, gfx::color color) {
            if (box.empty())
                return;
            if (radius <= 0) {
                p.stroke_rect(box, color, 2);
                return;
            }
            constexpr int edge = 2;
            const auto inner = inset(box, edge, edge);
            const auto line = [&](int y) {
                const int outer_pad = round_inset(box, radius, y);
                if (y < inner._top || y >= inner._bottom || inner.empty()) {
                    p.fill({box._left + outer_pad, y, box._right - outer_pad, y + 1}, color);
                } else {
                    const int pad = round_inset(inner, radius - edge, y);
                    p.fill({box._left + outer_pad, y, inner._left + pad, y + 1}, color);
                    p.fill({inner._right - pad, y, box._right - outer_pad, y + 1}, color);
                }
            };
            const int cap = std::min(std::max(radius, edge), box.height() / 2);
            for (int y = 0; y < cap; ++y) {
                line(box._top + y);
                line(box._bottom - 1 - y);
            }
            if (box._top + cap < box._bottom - cap) {
                p.fill({box._left, box._top + cap, std::min(box._left + edge, box._right), box._bottom - cap}, color);
                p.fill({std::max(box._right - edge, box._left), box._top + cap, box._right, box._bottom - cap}, color);
            }
        }

        void dashed_box(gfx::painter &p, elt::rect box, elt::rect clip, gfx::color color) {
            if (box.empty())
                return;
            constexpr int dash = 3, step = dash * 2;
            for (int x = std::max(clip._left, box._left); x < std::min(clip._right, box._right); x += step) {
                const int right = std::min(x + dash, box._right);
                p.fill({x, box._top, right, box._top + 1}, color);
                p.fill({x, box._bottom - 1, right, box._bottom}, color);
            }
            for (int y = std::max(clip._top, box._top) + 1; y < std::min(clip._bottom, box._bottom) - 1; y += step) {
                const int bottom = std::min(y + dash, box._bottom - 1);
                p.fill({box._left, y, box._left + 1, bottom}, color);
                p.fill({box._right - 1, y, box._right, bottom}, color);
            }
        }

        std::string jsx_text(std::string_view value) {
            std::string result;
            for (const char ch : value)
                switch (ch) {
                    case '&':
                        result += "&amp;";
                        break;
                    case '<':
                        result += "&lt;";
                        break;
                    case '>':
                        result += "&gt;";
                        break;
                    case '{':
                        result += "&#123;";
                        break;
                    case '}':
                        result += "&#125;";
                        break;
                    case '\r':
                    case '\n':
                    case '\t':
                        result += ' ';
                        break;
                    default:
                        result += ch;
                        break;
                }
            return result;
        }

        std::string dims(int width, int height) {
            return std::to_string(width) + " x " + std::to_string(height);
        }

        struct property_edit {
                node_id _id;
                std::string _name;
                std::string _draft;
                core::prop_kind _kind;
                bool _replace{true};
        };

        struct color_label {
                node_id _id;
                std::string _name;
                gfx::color _value;
                std::string _text;
        };

        struct color_session {
                node_id _id;
                std::string _name;
                gfx::color _original;
                bool _was_modified;
                std::unique_ptr<runtime::react_host> _tool;
                std::optional<gfx::color> _written;
                bool _sampling{}, _pressed{};
                std::string _label;
                sample_guard _sample{};
        };

        std::string picker_script() {
            std::string script;
            for (const auto part : color_tool_parts)
                script.append(part);
            return script;
        }

        std::string prop_text(const runtime::live_property &prop) {
            if (const auto *flag = std::get_if<bool>(&prop._value))
                return *flag ? "true" : "false";
            if (const auto *number = std::get_if<int>(&prop._value)) {
                if (prop._name == "textAlign")
                    return *number < 0 ? "auto" : *number == 0 ? "left" : *number == 1 ? "center" : "right";
                return std::to_string(*number);
            }
            if (const auto *number = std::get_if<double>(&prop._value))
                return std::to_string(*number);
            if (const auto *str = std::get_if<std::string>(&prop._value))
                return *str;
            if (const auto *e = std::get_if<insets>(&prop._value))
                return core::format_spacing(*e);
            return core::format_color(std::get<gfx::color>(prop._value));
        }

        std::string load_bundle(const std::filesystem::path &path) {
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            if (!input)
                throw std::runtime_error("Cannot open bundle");
            const auto n = input.tellg();
            if (n < 0 || n > 16 * 1024 * 1024)
                throw std::runtime_error("Invalid bundle size (limit: 16 MiB)");
            std::string code(static_cast<std::size_t>(n), '\0');
            input.seekg(0);
            if (!input.read(code.data(), n))
                throw std::runtime_error("Cannot read bundle");
            return code;
        }

        std::string_view kind_name(const core::uitree &tree, node_id id) {
            const auto name = tree.type_name(id);
            return name.empty() ? "control" : name;
        }

        enum class inspect_id : std::uint64_t {};

        struct inspect_node {
                std::optional<inspect_id> _parent;
                std::optional<node_id> _native;
                std::string _name;
                std::vector<inspect_id> _children;
                std::vector<runtime::react_inspect_prop> _props;
                std::optional<runtime::react_source_location> _source{};
        };

        struct tree_row {
                inspect_id _id;
                int _depth;
                bool _closing{};
        };

        std::string fold(std::string_view text) {
            std::string result(text);
            for (auto &ch : result)
                if (ch >= 'A' && ch <= 'Z')
                    ch = static_cast<char>(ch + ('a' - 'A'));
            return result;
        }

        class measurer final : public gfx::text_measurer {
            public:
                measurer(const wnd &window, float scale) : _window(window), _scale(scale) {}

                gfx::text_metrics measure_text(std::string_view text, gfx::font_desc font) const override {
                    return _window.measure_text(text, font, _scale);
                }

            private:
                const wnd &_window;
                float _scale;
        };

        class inspector {
            public:
                inspector(wnd &window, titlebar_layout &header, const std::filesystem::path &bundle)
                    : _window(window), _header(header), _input(bundle) {
                    load();
                }

                void activate_preview(std::unique_ptr<runtime::react_host> fresh) {
                    auto accepted = _input;
                    static_cast<void>(fresh->take_window_decor());
                    if (_elements_press)
                        _elements_ui.pointer(ui::ptr_phase::cancel, {});
                    _elements_press = false;
                    _source_node.reset();
                    ++_elements_epoch;
                    close_color(false);
                    _bundle.swap(accepted);
                    _host = std::move(fresh);
                    ++_scene_epoch;
                    _disabled_overrides.clear();
                    _style_offset = 0;
                    _selected.reset();
                    _hover.reset();
                    _labels.clear();
                    _branches.clear();
                    _nodes.clear();
                    _native_nodes.clear();
                    _roots.clear();
                    _search.clear();
                    _search_focus = false;
                    _tree_pending = true;
                    _tree_focus = false;
                    _pick = false;
                    _scroll = 0;
                    _style_error.clear();
                    _style_focus = _style_capture = false;
                    _wheel_rows = 0;
                    _failed = false;
                    _layout_area.reset();
                    _building = _status_error = false;
                    _status = is_jsx_source(_input) ? "JSX loaded" : "Bundle loaded";
                    _window.req_redraw();
                }

                std::unique_ptr<runtime::react_host> preview_candidate(std::string_view source) {
                    auto fresh = std::make_unique<runtime::react_host>();
                    fresh->enable_inspection();
                    fresh->evaluate(source);
                    if (fresh->committing())
                        throw std::runtime_error("Bundle left a React commit open");
                    return fresh;
                }

                void source_error(std::string message) {
                    // Keep the footer compact, with the complete compiler/runtime diagnostic in the console.
                    _status = message.substr(0, message.find_first_of("\r\n"));
                    if (_status.empty())
                        _status = "Could not load preview";
                    _status_error = true;
                    _building = false;
                    std::cerr << "eltviewer: " << message << '\n';
                    _window.req_redraw();
                }

                bool load() {
                    if (_input.empty())
                        return false;
                    try {
                        if (is_jsx_source(_input)) {
                            _jsx_pending.reset();
                            if (_jsx && _jsx->active())
                                _jsx->rebuild();
                            else
                                _jsx = std::make_unique<jsx_builder>(_input);
                            _jsx_poll = clock::now();
                            _building = true;
                            _status_error = false;
                            _status = "Compiling JSX";
                            _window.req_redraw();
                        } else {
                            activate_preview(preview_candidate(load_bundle(_input)));
                        }
                        return true;
                    } catch (const std::exception &e) {
                        source_error(e.what());
                        return false;
                    }
                }

                void open_bundle() {
                    cancel();
                    try {
                        if (auto path = pick_bundle(_input)) {
                            auto old = std::exchange(_input, std::move(*path));
                            if (is_jsx_source(_input)) {
                                // Keep watching erroneous JSX so saving a correction recovers the preview.
                                _jsx.reset();
                                _jsx_pending.reset();
                                load();
                            } else if (load()) {
                                // A successfully mounted script no longer needs the prior JSX worker.
                                _jsx.reset();
                                _jsx_pending.reset();
                            } else {
                                // Keep both the displayed preview and its original reload path alive.
                                _input = std::move(old);
                            }
                        }
                    } catch (const std::exception &e) {
                        source_error(e.what());
                    }
                }

                using clock = std::chrono::steady_clock;

                void update_jsx() {
                    if ((!_jsx || (!_jsx->needs_poll() && !_jsx_pending)) || clock::now() < _jsx_poll)
                        return;
                    using namespace std::chrono_literals;
                    _jsx_poll = clock::now() + 50ms;
                    try {
                        if (auto result = _jsx->poll()) {
                            _jsx_pending.reset();
                            if (!result->_graph) {
                                source_error("JSX build: " + result->_msg);
                                return;
                            }
                            auto fresh = std::make_unique<runtime::react_host>();
                            fresh->enable_inspection();
                            fresh->evaluate_modules(std::move(*result->_graph));
                            _jsx_pending = std::move(fresh);
                            _jsx_mount_deadline = clock::now() + 2s;
                        }
                        if (!_jsx_pending)
                            return;
                        _jsx_pending->drain_ready_tasks();
                        if (_jsx_pending->committing())
                            throw std::runtime_error("Bundle left a React commit open");
                        const auto *root = _jsx_pending->uitree().inspect(_jsx_pending->root());
                        // A real React commit can deliberately have no native children.
                        if (_jsx_pending->has_inspection_tree() || (root && !root->_children.empty())) {
                            activate_preview(std::move(_jsx_pending));
                        } else if (!_jsx_pending->next_task_delay() || clock::now() >= _jsx_mount_deadline) {
                            throw std::runtime_error(
                                "No Elate view mounted. Call render(...) from elate/react in the entry.");
                        }
                    } catch (const std::exception &e) {
                        _jsx_pending.reset();
                        source_error("JSX preview: " + std::string(e.what()));
                    }
                }

                std::optional<std::chrono::milliseconds> delay() const {
                    using namespace std::chrono;
                    auto delay = _host && !_failed ? _host->next_task_delay() : std::nullopt;
                    if ((_jsx && _jsx->needs_poll()) || _jsx_pending) {
                        const auto poll = std::max(milliseconds::zero(), ceil<milliseconds>(_jsx_poll - clock::now()));
                        if (!delay || poll < *delay)
                            delay = poll;
                    }
                    return delay;
                }

                bool committing() const {
                    return _host && _host->committing();
                }

                void tasks() {
                    update_jsx();
                    if (!_host || _failed)
                        return;
                    const auto before = _host->uitree().revision();
                    const auto inspection = _host->inspection_revision();
                    guarded([&] {
                        _host->drain_ready_tasks();
                    });
                    if (_host->uitree().revision() != before || _host->inspection_revision() != inspection)
                        _window.req_redraw();
                }

                void draw(gfx::painter &target, elt::rect px) {
                    const auto scale = _window.effective_scale();
                    _scale = scale;
                    _full = {0, 0, static_cast<int>(px.width() / scale), static_cast<int>(px.height() / scale)};
                    geometry();
                    layout();

                    gfx::scaled_painter p(target, scale);
                    p.fill(_full, chrome);
                    if (!_preview.empty()) {
                        const gfx::clip_guard clip(p, _preview);
                        for (int y = _preview._top + 7; y < _preview._bottom; y += 16)
                            for (int x = 7; x < _preview._right; x += 16)
                                p.fill({x, y, x + 2, y + 2}, dot);
                        const auto frame = workbench_rect(_viewport);
                        const auto body_px = viewport_px();
                        const auto card_px = preview_card_px(body_px);
                        const int border = std::max(1, gfx::scale_coord(1, _scale));
                        const int radius = gfx::scale_coord(card_radius, _scale);
                        const auto inner_px = inset(card_px, border, border);
                        const elt::rect head_px{inner_px._left, inner_px._top, inner_px._right, body_px._top};
                        const elt::rect head{frame._left, frame._top - _device_header._height + 1, frame._right,
                                             frame._top};
                        round_bands(card_px, radius, [&](elt::rect band) {
                            target.fill(band, line);
                        });
                        gfx::scaled_painter viewport_painter(target, render_scale(), origin_px());
                        const bool ready = _host && !committing();
                        round_bands(inner_px, std::max(0, radius - border), [&](elt::rect band) {
                            if (const auto part = band.intersect(head_px); !part.empty())
                                target.fill(part, raised);
                            if (const auto part = band.intersect(body_px); !part.empty()) {
                                target.fill(part, paper);
                                if (ready) {
                                    const gfx::clip_guard content_clip(target, part);
                                    _host->controls().paint(viewport_painter);
                                }
                            }
                        });
                        p.fill({head._left, head._bottom - 1, head._right, head._bottom}, line);
                        draw_device_header(p, head);
                        if (!ready) {
                            caption(p, inset(frame, 18, 12),
                                    _host ? "React commit incomplete. Press F5 to reload."
                                          : "Open a trusted JSX source or JS bundle (Ctrl+O)",
                                    ink);
                        }
                        if (_host && _open && !committing())
                            draw_overlay(p);
                    }
                    draw_ui_scale(p);
                    if (_open)
                        draw_elements(p);
                    draw_titlebar(p);
                    if (_status_error || _building)
                        draw_status(p);
                    if (_color && !committing()) {
                        if (!_host || !_selected || property_target(*_selected) != _color->_id)
                            close_color(false);
                        else
                            draw_color(p);
                    }
                }

                void key(const ev::key &event) {
                    const auto &input = event._input;
                    if (_color && (input._code == key_code::f5 || input._code == key_code::f12 ||
                                   (input._code == key_code::r && input._mods._ctrl))) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            close_color(false);
                            cancel();
                            if (input._code == key_code::f12)
                                toggle_elements();
                            else
                                load();
                        }
                        return;
                    }
                    if (_color) {
                        if (!_color->_sampling)
                            tool_input(_color->_tool->controls().key(input));
                        return;
                    }
                    if (input._code == key_code::k && input._mods._ctrl && input._mods._shift) {
                        if (input._phase == core::input::key_phase::down && !input._repeat && _host && _selected &&
                            _open && !committing() && _pane == pane::styles) {
                            if (const auto native = property_target(*_selected)) {
                                auto list = properties(*native);
                                for (std::size_t i = 0; i < list.size(); ++i)
                                    if (list[i]._kind == core::prop_kind::color) {
                                        open_color(*native, list[i]);
                                        break;
                                    }
                            }
                        }
                        return;
                    }
                    if (input._code == key_code::c && input._mods._ctrl && input._mods._shift) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            cancel();
                            if (!_open)
                                toggle_elements();
                            _pick = !_pick;
                            _hover.reset();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (input._code == key_code::o && input._mods._ctrl) {
                        if (input._phase == core::input::key_phase::down && !input._repeat)
                            open_bundle();
                        return;
                    }
                    if (input._code == key_code::f12 || input._code == key_code::f5 ||
                        (input._code == key_code::r && input._mods._ctrl)) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            cancel();
                            if (input._code == key_code::f12)
                                toggle_elements();
                            else {
                                load();
                            }
                        }
                        return;
                    }
                    if (input._code == key_code::d && input._mods._ctrl && input._mods._shift) {
                        if (input._phase == core::input::key_phase::down && !input._repeat) {
                            cancel();
                            _title_focus = true;
                            _title_ui.focus(true);
                            title_event("open-dpi");
                        }
                        return;
                    }
                    if (input._code == key_code::f && input._mods._ctrl && !input._mods._shift) {
                        if (input._phase == core::input::key_phase::down) {
                            if (!_open)
                                toggle_elements();
                            _source_node.reset();
                            _search_focus = true;
                            blur_title();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (_open && _style_focus && !_title_menu && !_title_focus && !_search_focus && !_tree_focus &&
                        !input._mods._alt && !input._mods._super) {
                        _style_keyboard = true;
                        _styles_ui.key(input);
                        style_actions();
                        _window.req_redraw();
                        return;
                    }
                    if (title_key(input))
                        return;
                    if (_search_focus) {
                        if (input._phase == core::input::key_phase::down)
                            search_key(input);
                        return;
                    }
                    if (_pick && input._code == key_code::escape) {
                        _pick = false;
                        _hover.reset();
                        _window.req_redraw();
                        return;
                    }
                    if (elements_key(input))
                        return;
                    if (_open && _tree_focus && tree_key(input))
                        return;
                    if (_host && !_failed)
                        guarded([&] {
                            apply(_host->controls().key(input));
                        });
                }

                void pointer(const ev::ptr &event) {
                    if (_color) {
                        if (_color->_sampling)
                            return;
                        const auto pos = logical_pos(event._pos);
                        if (event._phase != ev::ptr_phase::down || _color->_pressed ||
                            visible_color_box().contains(pos)) {
                            color_pointer(event);
                            return;
                        }
                        // An invalid input stays open. Never pass a click through a pane that will move on close.
                        const bool reflows = _style_offset != 0 && _details.contains(pos);
                        tool_message("outside");
                        if (_color || reflows)
                            return;
                    }
                    if (event._phase == ev::ptr_phase::cancel) {
                        cancel();
                        pointer_leave();
                        return;
                    }
                    const auto pos = logical_pos(event._pos);
                    const auto view = view_pos(event._pos);
                    const bool motion = event._phase == ev::ptr_phase::move;
                    if (event._phase == ev::ptr_phase::down && event._btn == ev::btn::left) {
                        if (const auto action = ui_scale_button_at(pos)) {
                            _ui_scale_press = *action;
                            _window.req_redraw();
                            return;
                        }
                    }
                    if (_ui_scale_press) {
                        if (event._phase == ev::ptr_phase::up) {
                            const auto action = ui_scale_button_at(pos);
                            if (action && *action == *_ui_scale_press) {
                                if (*_ui_scale_press == 1)
                                    _window.set_ui_scale(1.0f);
                                else
                                    _window.set_ui_scale(_window.ui_scale() + (*_ui_scale_press == 0 ? -0.25f : 0.25f));
                            }
                            _ui_scale_press.reset();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (motion || event._phase == ev::ptr_phase::down || event._phase == ev::ptr_phase::up)
                        update_chrome_hover(pos);
                    if (!_style_capture && !_elements_press && !_split_drag && !_panel_press && !_preview_press &&
                        !_pan_start && title_pointer(event, pos))
                        return;
                    if (event._phase == ev::ptr_phase::down && !_details.contains(pos))
                        _style_focus = false;
                    if (!_elements_press && !_pan_start && !_split_drag && styles_pointer(event, pos))
                        return;
                    if (_pan_start || event._btn == ev::btn::middle) {
                        if (event._phase == ev::ptr_phase::down && _preview.contains(pos)) {
                            _pan_start = pos;
                            _pan_base = _pan;
                            preview_hover(std::nullopt);
                        } else if (_pan_start && event._phase == ev::ptr_phase::move) {
                            _pan = {_pan_base._x + pos._x - _pan_start->_x, _pan_base._y + pos._y - _pan_start->_y};
                            clamp_pan();
                            _window.req_redraw();
                        } else if (event._phase == ev::ptr_phase::up)
                            _pan_start.reset();
                        return;
                    }
                    if (event._btn != ev::btn::left && event._btn != ev::btn::none)
                        return;
                    layout();
                    if (_split_drag) {
                        if (event._phase == ev::ptr_phase::up)
                            _split_drag = false;
                        if (event._phase != ev::ptr_phase::down) {
                            if (_stacked)
                                _preferred_stage_height = std::max(1, pos._y - workbar);
                            else
                                _preferred_panel = std::clamp(_full._right - pos._x, 300, 860);
                            geometry();
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (event._phase == ev::ptr_phase::down) {
                        if (!_elements_press && !_style_capture && splitter().contains(pos)) {
                            _split_drag = true;
                            preview_hover(std::nullopt);
                            return;
                        }
                    }
                    if (elements_pointer(event, pos))
                        return;
                    if (event._phase == ev::ptr_phase::down) {
                        if (_open && (_panel.contains(pos) || _pick))
                            _panel_press = pos;
                        else {
                            _panel_press.reset();
                            _search_focus = false;
                            _tree_focus = false;
                        }
                        _preview_press = !_panel_press && _preview.contains(pos) && _viewport.contains(view);
                    }
                    preview_hover(!_pick && !_panel_press && _preview.contains(pos) && _viewport.contains(view)
                                      ? std::optional{view}
                                      : std::nullopt);
                    if (motion && !_preview_press)
                        update_hover(pos, view);
                    if (_panel_press) {
                        if (event._phase == ev::ptr_phase::up) {
                            const auto start = std::exchange(_panel_press, std::nullopt);
                            if (std::abs(pos._x - start->_x) < 10 && std::abs(pos._y - start->_y) < 10)
                                activate(*start, pos, view);
                            _window.req_redraw();
                        }
                        return;
                    }
                    if (!_host || !_preview_press || _failed)
                        return;
                    using ui::ptr_phase;
                    const auto phase = event._phase == ev::ptr_phase::down ? ptr_phase::down
                                       : event._phase == ev::ptr_phase::up ? ptr_phase::up
                                                                           : ptr_phase::move;
                    if (phase == ptr_phase::up)
                        _preview_press = false;
                    guarded([&] {
                        apply(_host->controls().pointer(phase, view));
                    });
                }

                void wheel(const ev::wheel &event) {
                    const auto pos = logical_pos(event._pos);
                    if (_open && _details.contains(pos) && style_view().contains(pos) &&
                        (!_color || (!_color->_sampling && !_color->_pressed))) {
                        _style_offset = std::clamp(_style_offset - static_cast<int>(event._steps * 40), 0,
                                                   _styles_ui.scroll_limit());
                        _window.req_redraw();
                        return;
                    }
                    if (_color || _title_menu)
                        return;
                    if (_preview.contains(pos) && !_preview_press && !_pick) {
                        _pan._y += static_cast<int>(std::lround(event._steps * 48));
                        clamp_pan();
                        preview_hover(std::nullopt);
                        _window.req_redraw();
                        return;
                    }
                    if (!_open || !_tree.contains(pos) || pos._y < tree_origin() || pos._y >= _tree._bottom - crumbs_h)
                        return;
                    _wheel_rows -= event._steps * 3.0f;
                    const int rows = static_cast<int>(_wheel_rows);
                    _wheel_rows -= static_cast<float>(rows);
                    shift(rows);
                    update_hover(pos);
                    _window.req_redraw();
                }

                void pointer_leave() {
                    title_hover(std::nullopt);
                    _styles_ui.hover(std::nullopt);
                    const bool redraw = _elements_ui.hover(std::nullopt) || _pointer.has_value() || _hover.has_value();
                    _pointer.reset();
                    _hover.reset();
                    preview_hover(std::nullopt);
                    if (redraw)
                        _window.req_redraw();
                }

                void sample_result(const ev::screen_pick &event) {
                    if (!_host || !_selected || !_color ||
                        !_color->_sample.matches(event._request, _scene_epoch, property_target(*_selected)) ||
                        !std::exchange(_color->_sampling, false))
                        return;
                    const auto props = _host->live_properties(_color->_id);
                    const auto expected = _color->_written.value_or(_color->_original);
                    if (std::none_of(props.begin(), props.end(), [&](const auto &p) {
                            return p._name == _color->_name && p._value == core::prop_value{expected};
                        })) {
                        close_color(false);
                        return;
                    }
                    if (event._status == ev::pick_status::selected) {
                        const gfx::color c{static_cast<unsigned char>(event._rgb >> 16),
                                           static_cast<unsigned char>(event._rgb >> 8),
                                           static_cast<unsigned char>(event._rgb)};
                        tool_message("sample:" + core::format_color(c));
                    } else
                        tool_message(event._status == ev::pick_status::unavailable ? "unavailable" : "cancelled");
                }

                void focus(bool active) {
                    _styles_ui.focus(active);
                    if (!active && _color && !_color->_sampling)
                        close_color(false);
                    _elements_ui.focus(active);
                    if (!active) {
                        cancel();
                        pointer_leave();
                        _window.req_redraw();
                    }
                    if (_host && !committing() && _host->controls().window_focus(active))
                        _window.req_redraw();
                }

            private:
                elt::pt logical_pos(elt::ptf pos) const {
                    return _window.to_ui(pos);
                }

                template <typename action_t>
                void guarded(action_t action) {
                    try {
                        action();
                        if (committing())
                            throw std::runtime_error("React callback left a commit open; reload the bundle");
                    } catch (const std::exception &e) {
                        _failed = true;
                        _status = e.what();
                        _status_error = true;
                        _window.req_redraw();
                    }
                }

                void apply(ui::input_result result) {
                    if (result._click)
                        _host->click(*result._click);
                    if (result._change) {
                        _host->controls().dispatch_value(*result._change);
                        _host->drain_ready_tasks();
                    }
                    if (result._handled || result._click || result._change)
                        _window.req_redraw();
                }

                void cancel() {
                    if (_style_capture)
                        _styles_ui.pointer(ui::ptr_phase::cancel);
                    _style_capture = false;
                    if (_elements_press)
                        _elements_ui.pointer(ui::ptr_phase::cancel, {});
                    _elements_press = false;
                    if (_host && !committing() && _preview_press)
                        apply(_host->controls().pointer(ui::ptr_phase::cancel));
                    _preview_press = false;
                    _panel_press.reset();
                    _split_drag = false;
                    _pan_start.reset();
                    _ui_scale_press.reset();
                    blur_title();
                    preview_hover(std::nullopt);
                }

                // Cache native glyph metrics only. The React component positions and truncates the
                // filename, so the drag region can never diverge from the mark actually rendered.
                void measure_title() {
                    if (_metrics_scale == _scale && _measured_bundle == _bundle && !_title_metrics.empty())
                        return;
                    _metrics_scale = _scale;
                    _measured_bundle = _bundle;
                    const auto measure = [&](std::string_view text, gfx::font_desc font) {
                        return _window.measure_text(text, font, _scale)._size._w;
                    };
                    const auto filename = _bundle.filename().u8string();
                    const std::string_view name{reinterpret_cast<const char *>(filename.data()), filename.size()};
                    int longest = 0;
                    for (const auto value : dpi_labels)
                        longest = std::max(longest, measure(value, code));
                    _title_metrics = "\"name\":" + json_string(name) +
                                     ",\"brand\":" + std::to_string(measure("Elate Viewer", brand_font)) +
                                     ",\"dash\":" + std::to_string(measure("—", code)) +
                                     ",\"suffix\":" + std::to_string(measure("…", code)) +
                                     ",\"dpi\":" + std::to_string(measure("DPI", code)) +
                                     ",\"longDpi\":" + std::to_string(longest) + ",\"presets\":[";
                    for (std::size_t i = 0; i < widths.size(); ++i) {
                        if (i)
                            _title_metrics += ',';
                        const bool adaptive = i + 1 == widths.size();
                        _title_metrics += std::to_string(measure(width_labels[i], adaptive ? preset_label : code) +
                                                         (adaptive ? 1 : 0));
                    }
                    _title_metrics += "],\"nameWidths\":[";
                    for (std::size_t i = 0; i < name.size();) {
                        if (i)
                            _title_metrics += ',';
                        do {
                            ++i;
                        } while (i < name.size() && (static_cast<unsigned char>(name[i]) & 0xc0) == 0x80);
                        _title_metrics += std::to_string(measure(name.substr(0, i), code));
                    }
                    _title_metrics += ']';
                }

                void arrange_device_header() {
                    const auto title = _host ? _host->window_title() : std::string_view{"Preview"};
                    const int width = gfx::unscale_coord(render_extent()._w, _scale);
                    auto &heading = _device_header;
                    if (heading._width == width && heading._dpi == _dpi_index && heading._scale == _scale &&
                        heading._ui_scale == _window.ui_scale() &&
                        heading._title == title)
                        return;
                    heading._title = title;
                    heading._width = width;
                    heading._dpi = _dpi_index;
                    heading._scale = _scale;
                    heading._ui_scale = _window.ui_scale();
                    heading._file_label = "elate://" + std::string(title);
                    const auto label = dpi_labels[_dpi_index];
                    const auto device_scale = _window.scale();
                    const auto device_dpi = static_cast<int>(std::lround(device_scale * 96.0f));
                    const auto ui_percent = static_cast<int>(std::lround(_window.ui_scale() * 100.0f));
                    const auto badge = "Device " + std::to_string(device_dpi) + " DPI (" + scale_text(device_scale) +
                                       "x) · UI " + std::to_string(ui_percent) + "% (" +
                                       scale_text(_window.ui_scale()) + "x) · Preview " +
                                       std::string(label.substr(0, label.size() - 1)) + " DPI)";
                    const auto measure = [&](std::string_view text) {
                        // The design uses seven logical pixels per Space Mono cell. Raster advance can
                        // round down at fractional monitor DPI; it must not collapse a designed line.
                        const auto cells = std::count_if(text.begin(), text.end(), [](unsigned char byte) {
                            return (byte & 0xc0) != 0x80;
                        });
                        const auto design_width =
                            std::min<std::ptrdiff_t>(cells, std::numeric_limits<int>::max() / device_code_advance);
                        return std::max(_window.measure_text(text, code, _scale)._size._w,
                                        static_cast<int>(design_width) * device_code_advance);
                    };
                    const int room = std::max(1, width - 2 * device_padding);
                    const int name_width = measure(heading._file_label);
                    heading._stacked = name_width > room - measure("Layout");
                    heading._title_width = heading._stacked ? room : name_width;
                    if (heading._stacked && name_width > room) {
                        const auto short_title = std::string_view(heading._file_label);
                        std::size_t last = std::min(short_title.size(), static_cast<std::size_t>(room));
                        while (last > 0 && last < short_title.size() &&
                               (static_cast<unsigned char>(short_title[last]) & 0xc0) == 0x80)
                            --last;
                        const int suffix_width = measure("…");
                        while (last > 0 && measure(short_title.substr(0, last)) + suffix_width > room) {
                            --last;
                            while (last > 0 && (static_cast<unsigned char>(short_title[last]) & 0xc0) == 0x80)
                                --last;
                        }
                        heading._file_label.resize(last);
                        heading._file_label += "…";
                    }
                    const int badge_width = heading._stacked ? room : room - heading._title_width;
                    heading._badge_lines.clear();
                    auto rest = std::string_view(badge);
                    while (!rest.empty()) {
                        std::size_t end = rest.find(' ');
                        while (end != std::string_view::npos) {
                            const auto next = rest.find(' ', end + 1);
                            if (measure(rest.substr(0, next)) > badge_width)
                                break;
                            end = next;
                        }
                        heading._badge_lines.emplace_back(rest.substr(0, end));
                        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
                    }
                    const int lines = static_cast<int>(heading._badge_lines.size()) + (heading._stacked ? 1 : 0);
                    heading._height = lines * device_code_line + 10;
                }

                void draw_device_header(gfx::painter &p, elt::rect box) const {
                    const auto &heading = _device_header;
                    const int left = box._left + device_padding, right = box._right - device_padding;
                    const int split = heading._stacked ? left : left + heading._title_width;
                    const int title_bottom = heading._stacked ? box._top + 4 + device_code_line : box._bottom - 1;
                    caption(
                        p,
                        {left, box._top + (heading._stacked ? 4 : 0), heading._stacked ? right : split, title_bottom},
                        heading._file_label, muted, code);
                    int y = box._top + 4 + (heading._stacked ? device_code_line : 0);
                    for (const auto &badge : heading._badge_lines) {
                        const auto align =
                            heading._badge_lines.size() == 1 ? gfx::text_align::right : gfx::text_align::left;
                        caption(p, {split, y, right, y + device_code_line}, badge, accent, code, align);
                        y += device_code_line;
                    }
                }

                void geometry() {
                    const auto old_viewport = _viewport;
                    const auto old_preview = _preview;
                    const int previous_source_rows = source_rows(), previous_source_width = _tree.width();
                    const auto *source = _source_node ? selected_source() : nullptr;
                    const bool anchor_visible = source && source->_line >= _source_first &&
                                                source->_line < _source_first + previous_source_rows;
                    const auto old_header_height = _device_header._height;
                    _footer = std::max(workbar, _full._bottom);
                    _stacked = _open && _full.width() < stack_width;
                    const int width =
                        _open ? (_stacked ? _full.width() : std::min(_preferred_panel, _full.width() * 3 / 5)) : 0;
                    const int preview_width = _stacked ? _full.width() : _full._right - width;
                    const int desired = widths[_width_index];
                    const int height = _host ? static_cast<int>(std::lround(_host->window_client_sz()._h)) : 480;
                    const int width_inside_border = desired ? desired - 2 : preview_width - card_gutter * 2 - 2;
                    _viewport = {0, 0, std::max(1, width_inside_border), height};
                    arrange_device_header();
                    int panel_top = workbar;
                    if (_stacked) {
                        const int room = _footer - workbar;
                        const int min_stage = std::min(85, room / 2);
                        const int min_inspector =
                            std::min(_preferred_stage_height ? (_full.width() < 460 ? 228 : 112) : 280, room / 2);
                        const int device_height = gfx::unscale_coord(render_extent()._h, _scale) +
                                                  _device_header._height + 2 * card_gutter + 1;
                        const int preferred = _preferred_stage_height ? _preferred_stage_height : device_height;
                        panel_top += std::clamp(preferred, min_stage, room - min_inspector);
                    }
                    const int x = _stacked ? 0 : preview_width;
                    _panel = width > 0 ? elt::rect{x, panel_top, _full._right, _footer} : elt::rect{};
                    _preview = {0, workbar, preview_width, _stacked ? panel_top : _full._bottom};
                    const bool columns = width >= 460;
                    _details_top = columns ? panel_top : panel_top + (_footer - panel_top) * 2 / 5;
                    const int middle = columns ? x + width * 115 / 215 : x;
                    _details = {middle, _details_top, _full._right, _footer};
                    _tree = {x, panel_top, columns ? middle : _full._right, columns ? _footer : _details_top};
                    // A shorter pane must not scroll the selected JSX callsite off-screen. Do not
                    // recenter after deliberate scrolling if the user was reading a different part.
                    if (anchor_visible &&
                        (source_rows() != previous_source_rows || _tree.width() != previous_source_width)) {
                        if (source->_line < _source_first || source->_line >= _source_first + source_rows())
                            _source_first = source->_line - source_rows() / 3;
                        const int next_columns = std::max(4, (_tree.width() - 55) / 7);
                        const int col = source->_column - 1;
                        if (col >= _source_column &&
                            col < _source_column + std::max(4, (previous_source_width - 55) / 7) &&
                            col >= _source_column + next_columns)
                            _source_column = std::max(0, col - next_columns / 3);
                        move_source(0, 0);
                    }
                    clamp_pan();
                    shift(0);
                    if (old_viewport != _viewport || old_preview != _preview ||
                        old_header_height != _device_header._height) {
                        _hover.reset();
                        preview_hover(std::nullopt);
                    }
                }

                float render_scale() const {
                    return dpis[_dpi_index];
                }

                elt::sz render_extent() const {
                    return {gfx::scale_coord(_viewport.width(), render_scale()),
                            gfx::scale_coord(_viewport.height(), render_scale())};
                }

                elt::pt origin_px() const {
                    const auto size = render_extent();
                    const int available = gfx::scale_coord(_preview.width(), _scale);
                    const int border = std::max(1, gfx::scale_coord(1, _scale));
                    const int left = available - size._w >= 2 * border ? (available - size._w) / 2
                                                                       : gfx::scale_coord(card_gutter, _scale);
                    return {left + gfx::scale_coord(_pan._x, _scale),
                            gfx::scale_coord(workbar + card_gutter + _device_header._height + _pan._y, _scale)};
                }

                void clamp_pan() {
                    const auto size = render_extent();
                    const int width = gfx::unscale_coord(size._w, _scale);
                    const int height = gfx::unscale_coord(size._h, _scale);
                    const int pan_x =
                        width + 2 <= _preview.width() ? 0 : std::max(0, width - _preview.width() + card_gutter * 2);
                    const int pan_y =
                        std::max(0, height - _preview.height() + 2 * card_gutter + _device_header._height + 1);
                    _pan._x = std::clamp(_pan._x, -pan_x, 0);
                    _pan._y = std::clamp(_pan._y, -pan_y, 0);
                }

                elt::rect viewport_px() const {
                    const auto pos = origin_px();
                    const auto size = render_extent();
                    return {pos._x, pos._y, pos._x + size._w, pos._y + size._h};
                }

                elt::rect preview_card_px(elt::rect body) const {
                    const int border = std::max(1, gfx::scale_coord(1, _scale));
                    return {body._left - border, body._top - gfx::scale_coord(_device_header._height, _scale),
                            body._right + border, body._bottom + border};
                }

                elt::pt view_pos(elt::ptf pos) const {
                    const auto body = viewport_px();
                    const elt::pt pixel = _window.to_physical(pos);
                    if (body.contains(pixel)) {
                        const int border = std::max(1, gfx::scale_coord(1, _scale));
                        const auto inner = inset(preview_card_px(body), border, border);
                        const int pad = round_inset(inner, gfx::scale_coord(card_radius, _scale) - border, pixel._y);
                        if (pixel._x < inner._left + pad || pixel._x >= inner._right - pad)
                            return {-1, -1};
                    }
                    return {gfx::unscale_coord(pixel._x, render_scale(), body._left),
                            gfx::unscale_coord(pixel._y, render_scale(), body._top)};
                }

                elt::rect workbench_rect(elt::rect area) const {
                    const auto origin = origin_px();
                    const auto convert = [&](int dp, int offset) {
                        return gfx::unscale_coord(gfx::scale_coord(dp, render_scale(), offset), _scale);
                    };
                    return {convert(area._left, origin._x), convert(area._top, origin._y),
                            convert(area._right, origin._x), convert(area._bottom, origin._y)};
                }

                int tree_origin() const {
                    return _tree._top + bar + 8;
                }

                int visible() const {
                    return std::max(
                        0,
                        (std::min(_tree._bottom, _footer) - (_selected ? 24 : 0) - crumbs_h - tree_origin()) / row_h);
                }

                void shift(int delta) {
                    _scroll = std::clamp(_scroll + delta, 0, std::max(0, static_cast<int>(_rows.size()) - visible()));
                }

                const inspect_node *inspect(inspect_id id) const {
                    const auto it = _nodes.find(id);
                    return it == _nodes.end() ? nullptr : &it->second;
                }

                std::optional<node_id> native_id(inspect_id id) const {
                    const auto *item = inspect(id);
                    return item ? item->_native : std::nullopt;
                }

                void add_node(inspect_id id, std::optional<inspect_id> parent, std::optional<node_id> native,
                              std::string name, std::vector<runtime::react_inspect_prop> props = {},
                              std::optional<runtime::react_source_location> source = {}) {
                    _nodes.emplace(id, inspect_node{parent, native, std::move(name), {}, std::move(props), source});
                    if (native)
                        _native_nodes.emplace(*native, id);
                    if (parent)
                        _nodes.at(*parent)._children.push_back(id);
                    else
                        _roots.push_back(id);
                }

                void refresh_tree() {
                    _roots.clear();
                    _nodes.clear();
                    _native_nodes.clear();
                    const auto &tree = _host->uitree();
                    const bool react = _host->has_inspection_tree();
                    if (_react != react) {
                        _selected.reset();
                        _hover.reset();
                        _branches.clear();
                    }
                    _react = react;
                    if (_react) {
                        for (const auto &item : _host->inspection_tree()) {
                            const auto id = static_cast<inspect_id>(item._id);
                            const auto parent =
                                item._parent ? std::optional{static_cast<inspect_id>(item._parent)} : std::nullopt;
                            add_node(id, parent, item._native, item._name, item._props, item._source);
                        }
                    } else {
                        // Existing bundles still render and can be inspected after an upgrade.
                        std::vector<node_id> pending{_host->root()};
                        while (!pending.empty()) {
                            const auto id = pending.back();
                            pending.pop_back();
                            const auto *state = tree.inspect(id);
                            if (!state)
                                continue;
                            const auto parent =
                                state->_parent ? std::optional{static_cast<inspect_id>(*state->_parent)} : std::nullopt;
                            add_node(static_cast<inspect_id>(id), parent, id,
                                     parent ? std::string(kind_name(tree, id)) : "window");
                            pending.insert(pending.end(), state->_children.rbegin(), state->_children.rend());
                        }
                    }
                    std::erase_if(_branches, [&](const auto &entry) {
                        return !inspect(entry.first);
                    });
                    if (_selected && !inspect(*_selected)) {
                        _source_node.reset();
                        _selected.reset();
                    }
                    if (_source_node) {
                        const auto *source = selected_source();
                        if (!source)
                            _source_node.reset();
                        else if (_source_site != std::array{source->_file, source->_line, source->_column})
                            open_source(*_source_node);
                    }
                    if (_hover && !inspect(*_hover))
                        _hover.reset();
                    rebuild_rows();
                }

                bool branch_expanded(inspect_id id, int depth) const {
                    const auto state = _branches.find(id);
                    // Show the app and its first component level, leaving deeper host wrappers expandable.
                    return state != _branches.end() ? state->second : !_react || depth < 3;
                }

                bool matches(const inspect_node &item) const {
                    const auto includes = [&](std::string_view value) {
                        return fold(value).find(_search) != std::string::npos;
                    };
                    if (includes(item._name))
                        return true;
                    for (const auto &prop : item._props)
                        if (includes(prop._name) || includes(prop._value))
                            return true;
                    const auto *state = item._native ? _host->uitree().inspect(*item._native) : nullptr;
                    return state && includes(state->_text);
                }

                void rebuild_rows() {
                    _rows.clear();
                    if (!_host || committing())
                        return;
                    std::unordered_set<inspect_id> shown;
                    if (!_search.empty()) {
                        for (const auto &[id, item] : _nodes) {
                            if (!matches(item))
                                continue;
                            for (auto current = std::optional{id}; current && shown.insert(*current).second;
                                 current = inspect(*current)->_parent) {}
                        }
                    }
                    std::vector<tree_row> pending;
                    for (auto it = _roots.rbegin(); it != _roots.rend(); ++it)
                        pending.push_back({*it, 0});
                    while (!pending.empty()) {
                        const auto entry = pending.back();
                        pending.pop_back();
                        if (!_search.empty() && !shown.contains(entry._id))
                            continue;
                        const auto &item = _nodes.at(entry._id);
                        _rows.push_back(entry);
                        if (entry._closing || (_search.empty() && !branch_expanded(entry._id, entry._depth)))
                            continue;
                        if (_react && _search.empty() && !item._children.empty())
                            pending.push_back({entry._id, entry._depth, true});
                        for (auto it = item._children.rbegin(); it != item._children.rend(); ++it)
                            pending.push_back({*it, entry._depth + 1});
                    }
                    shift(0);
                }

                void layout() {
                    if (!_host || committing())
                        return;
                    const auto &tree = _host->uitree();
                    const auto rev = tree.revisions()._layout;
                    const auto inspect_rev = _host->inspection_revision();
                    if (_tree_pending || _tree_rev != tree.revision() || _inspect_rev != inspect_rev) {
                        refresh_tree();
                        _tree_rev = tree.revision();
                        _inspect_rev = inspect_rev;
                        _tree_pending = false;
                    }
                    const auto scale = render_scale();
                    if (_layout_area == _viewport && _render_scale == scale && _layout_rev == rev)
                        return;
                    const measurer measure(_window, scale);
                    const auto start = std::chrono::steady_clock::now();
                    _host->controls().layout(_viewport, &measure);
                    _layout_duration = std::chrono::steady_clock::now() - start;
                    _native_bounds.clear();
                    for (const auto &entry : _host->controls().frame())
                        _native_bounds.emplace(entry._id, entry);
                    _layout_area = _viewport;
                    _layout_rev = rev;
                    _render_scale = scale;
                }

                elt::rect splitter() const {
                    if (_panel.empty())
                        return {};
                    if (_stacked)
                        return {0, _panel._top - 2, _full._right, _panel._top + 2};
                    const int x = _panel._left;
                    return {x - 4, _panel._top, x + 4, _footer};
                }

                elt::rect row_rect(int row) const {
                    const int y = tree_origin() + (row - _scroll) * row_h;
                    return {_tree._left + 10, y, _tree._right - 10, y + row_h};
                }

                int indent(const tree_row &row) const {
                    return std::min(row._depth, std::max(0, (_tree.width() - 120) / tree_indent)) * tree_indent;
                }

                std::optional<int> row_at(elt::pt pos) const {
                    if (_source_node || !_tree.contains(pos) || pos._y < tree_origin() ||
                        pos._y >= tree_origin() + visible() * row_h)
                        return std::nullopt;
                    const int index = _scroll + (pos._y - tree_origin()) / row_h;
                    if (index >= static_cast<int>(_rows.size()) || !row_rect(index).contains(pos))
                        return std::nullopt;
                    return index;
                }

                int row_of(inspect_id id) const {
                    const auto it = std::find_if(_rows.begin(), _rows.end(), [id](const auto &row) {
                        return row._id == id && !row._closing;
                    });
                    return it == _rows.end() ? -1 : static_cast<int>(it - _rows.begin());
                }

                std::optional<inspect_id> preview_hit(elt::pt pos, elt::pt view) const {
                    if (!_host || committing() || !_preview.contains(pos) || !_viewport.contains(view))
                        return std::nullopt;
                    const auto &frame = _host->controls().frame();
                    for (auto it = frame.rbegin(); it != frame.rend(); ++it) {
                        if (!it->_bounds.contains(view))
                            continue;
                        const auto found = _native_nodes.find(it->_id);
                        if (found == _native_nodes.end())
                            continue;
                        const auto parent = inspect(found->second)->_parent;
                        return parent && !native_id(*parent) ? *parent : found->second;
                    }
                    return std::nullopt;
                }

                void preview_hover(std::optional<elt::pt> view) {
                    if (_host && !_failed && !committing() && _host->controls().hover(view))
                        _window.req_redraw();
                }

                bool box_model_hover(std::optional<elt::pt> point) const {
                    if (!point || !_details.contains(*point))
                        return false;
                    const auto box = box_model_hover_rect();
                    return box && box->contains(*point);
                }

                void update_chrome_hover(elt::pt pos) {
                    const auto previous =
                        std::exchange(_pointer, _full.contains(pos) ? std::optional{pos} : std::nullopt);
                    const auto in_details = [&](std::optional<elt::pt> point) {
                        return point && _details.contains(*point);
                    };
                    if (in_details(previous) || in_details(_pointer)) {
                        const auto box = box_model_hover_rect();
                        const auto inside = [&](std::optional<elt::pt> point) {
                            return box && point && box->contains(*point);
                        };
                        if (inside(previous) != inside(_pointer))
                            _window.req_redraw();
                    }
                }

                void update_hover(elt::pt pos, elt::pt view = {}) {
                    std::optional<inspect_id> next;
                    if (_open && !committing()) {
                        if (const auto row = row_at(pos))
                            next = _rows[*row]._id;
                        else if (_pick)
                            next = preview_hit(pos, view);
                    }
                    if (std::exchange(_hover, next) != next)
                        _window.req_redraw();
                }

                void select(inspect_id id, bool reveal = false) {
                    if (!_host || committing() || !inspect(id))
                        return;
                    _elements_tab_focus = false;
                    _search_focus = false;
                    _tree_focus = true;
                    if (_selected != id) {
                        close_color(false);
                        _style_offset = 0;
                        _style_error.clear();
                        _style_focus = false;
                        _source_node.reset();
                    }
                    _selected = id;
                    if (reveal) {
                        if (row_of(id) < 0)
                            _search.clear();
                        for (auto parent = inspect(id)->_parent; parent; parent = inspect(*parent)->_parent)
                            _branches.insert_or_assign(*parent, true);
                        rebuild_rows();
                    }
                    const int index = row_of(id);
                    if (index >= 0 && visible() > 0) {
                        if (index < _scroll)
                            _scroll = index;
                        else if (index >= _scroll + visible())
                            _scroll = index - visible() + 1;
                        shift(0);
                    }
                }

                void toggle_branch(inspect_id id) {
                    const auto *state = inspect(id);
                    if (!state || state->_children.empty() || !_search.empty()) {
                        select(id);
                        return;
                    }
                    const auto row = row_of(id);
                    if (row < 0)
                        return;
                    _branches.insert_or_assign(id, !branch_expanded(id, _rows[row]._depth));
                    rebuild_rows();
                    if (_selected && row_of(*_selected) < 0)
                        select(id);
                }

                bool tree_key(const core::input::key_event &input) {
                    using enum key_code;
                    switch (input._code) {
                        case page_up:
                        case page_down:
                        case up:
                        case down:
                        case left:
                        case right:
                        case home:
                        case end:
                            break;
                        default:
                            return false;
                    }
                    if (input._phase != core::input::key_phase::down || !_host || committing() || _rows.empty())
                        return true;
                    const int current = _selected ? row_of(*_selected) : -1;
                    const int last = static_cast<int>(_rows.size()) - 1;
                    if (input._code == home || input._code == end || input._code == page_up ||
                        input._code == page_down || input._code == up || input._code == down) {
                        const int step = std::max(1, visible());
                        const bool forward = input._code == down || input._code == page_down || input._code == home;
                        const int direction = forward ? 1 : -1;
                        int next =
                            input._code == home ? 0
                            : input._code == end
                                ? last
                                : std::clamp(
                                      current +
                                          direction * (input._code == page_up || input._code == page_down ? step : 1),
                                      0, last);
                        while (next >= 0 && next <= last && _rows[next]._closing)
                            next += direction;
                        if (next < 0 || next > last) {
                            next = std::clamp(next, 0, last);
                            while (_rows[next]._closing)
                                next -= direction;
                        }
                        select(_rows[next]._id);
                    } else if (current >= 0) {
                        const auto id = _rows[current]._id;
                        if (const auto *state = inspect(id)) {
                            const bool expanded = !_search.empty() || branch_expanded(id, _rows[current]._depth);
                            if (input._code == left) {
                                if (!state->_children.empty() && expanded && _search.empty())
                                    toggle_branch(id);
                                else if (state->_parent)
                                    select(*state->_parent);
                            } else if (!expanded && !state->_children.empty())
                                toggle_branch(id);
                            else if (current < last && _rows[current + 1]._depth > _rows[current]._depth)
                                select(_rows[current + 1]._id);
                        }
                    }
                    _hover.reset();
                    _window.req_redraw();
                    return true;
                }

                // A React component is editable as a box only if it renders one top-level native control.
                std::optional<node_id> property_target(inspect_id id) const {
                    std::optional<node_id> target;
                    std::vector<inspect_id> pending{id};
                    while (!pending.empty()) {
                        const auto key = pending.back();
                        pending.pop_back();
                        const auto *item = inspect(key);
                        if (!item)
                            continue;
                        if (item->_native) {
                            if (target)
                                return std::nullopt;
                            target = item->_native;
                        } else
                            pending.insert(pending.end(), item->_children.begin(), item->_children.end());
                    }
                    return target;
                }

                static bool displayed_prop(const runtime::live_property &prop) {
                    return prop._modified || prop._authored || !prop._is_default;
                }

                std::vector<runtime::live_property> properties(node_id id) const {
                    auto result = _host->live_properties(id);
                    std::erase_if(result, [](const auto &prop) {
                        return !displayed_prop(prop);
                    });
                    return result;
                }

                void search_key(const core::input::key_event &input) {
                    using enum key_code;
                    if (input._code == escape || input._code == enter || input._code == down) {
                        _search_focus = false;
                        if (input._code == escape)
                            _search.clear();
                        else {
                            const auto match = std::find_if(_rows.begin(), _rows.end(), [&](const auto &row) {
                                return !row._closing && matches(_nodes.at(row._id));
                            });
                            if (match != _rows.end())
                                select(match->_id, true);
                            _window.req_redraw();
                            return;
                        }
                    } else if (input._code == backspace && !_search.empty())
                        _search.pop_back();
                    else if (input._code == del || (input._code == a && input._mods._ctrl))
                        _search.clear();
                    else if (_search.size() < 80 && !input._mods._ctrl && !input._mods._alt && !input._mods._super)
                        if (const auto ascii = core::input::ascii_key(input._code))
                            _search.push_back(*ascii);
                    _scroll = 0;
                    rebuild_rows();
                    _window.req_redraw();
                }

                std::optional<core::prop_value> parse_property(const property_edit &edit) const {
                    if (edit._kind == core::prop_kind::boolean) {
                        if (edit._draft == "true" || edit._draft == "false")
                            return edit._draft == "true";
                        return std::nullopt;
                    }
                    if (edit._kind == core::prop_kind::spacing) {
                        if (const auto e = core::parse_spacing(edit._draft)) {
                            if (*e == insets::uniform(e->_top))
                                return e->_top;
                            return *e;
                        }
                        return std::nullopt;
                    }
                    if (edit._kind == core::prop_kind::text)
                        return edit._draft;
                    if (edit._kind == core::prop_kind::color) {
                        auto color = core::parse_color(edit._draft);
                        if (!color && (edit._draft.size() == 3 || edit._draft.size() == 6))
                            color = core::parse_color("#" + edit._draft);
                        if (color)
                            return *color;
                        return std::nullopt;
                    }
                    if (edit._name == "textAlign") {
                        if (edit._draft == "auto")
                            return -1;
                        if (edit._draft == "left")
                            return 0;
                        if (edit._draft == "center")
                            return 1;
                        if (edit._draft == "right")
                            return 2;
                        return std::nullopt;
                    }
                    const auto *last = edit._draft.data() + edit._draft.size();
                    if (edit._kind == core::prop_kind::integer) {
                        int value{};
                        const auto result = std::from_chars(edit._draft.data(), last, value);
                        if (result.ec == std::errc{} && result.ptr == last)
                            return value;
                    } else if (edit._kind == core::prop_kind::number) {
                        double value{};
                        const auto result = std::from_chars(edit._draft.data(), last, value);
                        if (result.ec == std::errc{} && result.ptr == last && std::isfinite(value))
                            return value;
                    }
                    return std::nullopt;
                }

                std::string property_label(node_id id, const runtime::live_property &prop) const {
                    const auto *value = std::get_if<gfx::color>(&prop._value);
                    if (value) {
                        if (_color && _color->_id == id && _color->_name == prop._name && !_color->_label.empty() &&
                            _color->_written.value_or(_color->_original) == *value)
                            return _color->_label;
                        for (const auto &label : _labels)
                            if (label._id == id && label._name == prop._name && label._value == *value)
                                return label._text;
                    }
                    return prop_text(prop);
                }

                rect style_view() const {
                    return {_details._left + 1, std::min(_details._bottom, _details_top + tabs_h), _details._right,
                            _details._bottom};
                }

                rect color_box() const {
                    return _styles_ui.bounds("picker-anchor").value_or(rect{});
                }

                rect visible_color_box() const {
                    return color_box().intersect(style_view());
                }

                void draw_color(gfx::painter &p) {
                    const auto r = color_box();
                    const auto visible = r.intersect(style_view());
                    if (visible.empty())
                        return;
                    const gfx::clip_guard guard(p, visible);
                    const measurer measure(_window, _scale);
                    auto &scene = _color->_tool->controls();
                    scene.layout(r, &measure);
                    if (std::exchange(_focus_picker, false))
                        scene.key({key_code::tab, core::input::key_phase::down});
                    scene.paint(p);
                }

                void open_color(node_id id, const runtime::live_property &prop) {
                    const auto value = std::get<gfx::color>(prop._value);
                    _search_focus = false;
                    _tree_focus = false;
                    auto tool = std::make_unique<runtime::react_host>();
                    // Only the built-in tool context receives this callback; application bundles never do.
                    tool->on_message([this](std::string_view msg) {
                        if (_tool_actions.size() < 16 && msg.size() <= 96)
                            _tool_actions.emplace_back(msg);
                    });
                    tool->evaluate(picker_script());
                    _tool_actions.clear();
                    _color.emplace(color_session{
                        id, std::string(prop._name), value, prop._modified, std::move(tool), {}, false, false, {}});
                    tool_message("open:" + _preferred_color_format + ":" + core::format_color(value) +
                                 (_window.can_pick_screen_color() ? ":1" : ":0"));
                    _scroll_to_picker = _focus_picker = true;
                }

                void close_color(bool commit) {
                    if (!_color)
                        return;
                    _scroll_to_picker = _focus_picker = false;
                    auto session = std::move(*_color);
                    _color.reset();
                    if (session._sampling)
                        _window.cancel_screen_pick();
                    if (commit && !session._label.empty()) {
                        std::erase_if(_labels, [&](const auto &entry) {
                            return entry._id == session._id && entry._name == session._name;
                        });
                        // Non-HEX labels are display hints only. The live native RGBA remains authoritative.
                        if (!session._label.starts_with("#")) {
                            if (_labels.size() >= 128)
                                _labels.erase(_labels.begin());
                            _labels.push_back({session._id, session._name, session._written.value_or(session._original),
                                               std::move(session._label)});
                        }
                    }
                    if (!commit && session._written && _host && !committing()) {
                        // External JSX can replace a declaration while a popup is open. Only roll back
                        // our own last preview. Without a prior override, reset resolves the current theme.
                        for (const auto &prop : _host->live_properties(session._id)) {
                            if (prop._name != session._name || prop._value != core::prop_value{*session._written})
                                continue;
                            if (session._was_modified)
                                _host->set_live_prop(session._id, session._name, session._original);
                            else if (prop._modified)
                                _host->reset_live_prop(session._id, session._name);
                            break;
                        }
                    }
                    _window.req_redraw();
                }

                void flush_tool() {
                    // Never reenter/destroy QuickJS from inside a synchronous JS callback.
                    const auto actions = std::exchange(_tool_actions, {});
                    for (const auto &command : actions) {
                        if (!_color)
                            break;
                        if (command == "apply" || command == "cancel") {
                            close_color(command == "apply");
                            break;
                        }
                        auto &session = *_color;
                        if (command == "format:HEX" || command == "format:RGB" || command == "format:HSL") {
                            _preferred_color_format = command.substr(7);
                        } else if (command.starts_with("label:")) {
                            session._label = command.substr(6);
                        } else if (command.starts_with("preview:")) {
                            const auto value = core::parse_color(std::string_view(command).substr(8));
                            if (value && _host && !committing() &&
                                _host->set_live_prop(session._id, session._name, *value))
                                session._written = *value;
                        } else if (command == "sample" && !session._sampling) {
                            session._sampling = true;
                            session._sample = {++_sample_serial, _scene_epoch, session._id};
                            if (!_window.pick_screen_color(session._sample._request)) {
                                session._sampling = false;
                                session._tool->send_message("unavailable");
                            }
                        }
                    }
                    _window.req_redraw();
                }

                bool tool_message(std::string_view text) {
                    const bool handled = _color->_tool->send_message(text);
                    flush_tool();
                    return handled;
                }

                void tool_input(ui::input_result result) {
                    auto &host = *_color->_tool;
                    if (result._click)
                        host.click(*result._click);
                    if (result._change) {
                        host.controls().dispatch_value(*result._change);
                        host.drain_ready_tasks();
                    }
                    flush_tool();
                }

                void color_pointer(const ev::ptr &event) {
                    auto &s = *_color;
                    auto &scene = s._tool->controls();
                    const auto pos = logical_pos(event._pos);
                    using phase = ev::ptr_phase;
                    if (event._phase == phase::cancel) {
                        s._pressed = false;
                        tool_input(scene.pointer(ui::ptr_phase::cancel));
                        return;
                    }
                    if (event._btn != ev::btn::none && event._btn != ev::btn::left)
                        return;
                    const bool inside = visible_color_box().contains(pos);
                    if (event._phase == phase::down)
                        s._pressed = true;
                    if (scene.hover(inside ? std::optional{pos} : std::nullopt))
                        _window.req_redraw();
                    if (!s._pressed)
                        return;
                    const auto p = event._phase == phase::down ? ui::ptr_phase::down
                                   : event._phase == phase::up ? ui::ptr_phase::up
                                                               : ui::ptr_phase::move;
                    if (p == ui::ptr_phase::up)
                        s._pressed = false;
                    tool_input(scene.pointer(p, pos));
                }

                void toggle_elements() {
                    _source_node.reset();
                    _open = !_open;
                    _pick = false;
                    _hover.reset();
                    _search_focus = false;
                    _tree_focus = false;
                    _layout_area.reset();
                    geometry();
                    _window.req_redraw();
                }

                void activate(elt::pt start, elt::pt pos, elt::pt view) {
                    const auto hit = [start, pos](elt::rect box) {
                        return box.contains(start) && box.contains(pos);
                    };
                    if (!_open || !_host || committing())
                        return;
                    if (_pick && hit(_preview)) {
                        _pick = false;
                        if (const auto id = preview_hit(pos, view))
                            select(*id, true);
                        _hover.reset();
                        return;
                    }
                }

                void draw_titlebar(gfx::painter &p) {
                    measure_title();
                    const auto caps = _window.caps();
                    const auto truth = [](bool b) {
                        return b ? "true" : "false";
                    };
                    const auto snapshot = "{" + _title_metrics + ",\"windowWidth\":" + std::to_string(_full.width()) +
                                           ",\"widthIndex\":" + std::to_string(_width_index) +
                                           ",\"dpiIndex\":" + std::to_string(_dpi_index) +
                                           ",\"minimize\":" + truth(caps._minimize) +
                                          ",\"maximize\":" + truth(caps._maximize) +
                                          ",\"maximized\":" + truth(_window.state() == ui::wnd_state::maximized) + "}";
                    const measurer measure(_window, _scale);
                    _title_ui.draw(
                        p,
                        {0, 0, _full.width(), std::min(_full.height(), workbar + 24 * static_cast<int>(dpis.size()))},
                        &measure, "titlebar", snapshot);
                    title_actions();
                    _header = {_title_menu ? elt::rect{} : _title_ui.bounds("title-drag").value_or(elt::rect{}),
                               _window.client_sz(), _window.ui_scale()};
                }

                void title_actions() {
                    for (const auto &[name, value] : _title_ui.actions()) {
                        if (name == "menu") {
                            _title_menu = value == "1";
                            if (_title_menu)
                                _header._drag = {};
                        } else if (name == "open") {
                            open_bundle();
                        } else if (name == "reload") {
                            load();
                        } else if (name == "close") {
                            _window.req_close();
                        } else if (name == "minimize" && _window.caps()._minimize) {
                            static_cast<void>(_window.req_minimize());
                        } else if (name == "maximize" && _window.caps()._maximize) {
                            if (_window.state() == ui::wnd_state::maximized)
                                static_cast<void>(_window.req_restore());
                            else
                                static_cast<void>(_window.req_maximize());
                        } else if (name == "dpi" || name == "width") {
                            std::size_t i{};
                            const auto last = value.data() + value.size();
                            const auto [p, ec] = std::from_chars(value.data(), last, i);
                            if (ec != std::errc{} || p != last || i >= (name == "dpi" ? dpis.size() : widths.size()))
                                continue;
                            if (name == "dpi")
                                _dpi_index = i;
                            else
                                _width_index = i;
                            _pan = {};
                            geometry();
                            preview_hover(std::nullopt);
                        }
                    }
                }

                void title_event(std::string_view name, std::string_view value = {}) {
                    if (_title_ui.event(name, value)) {
                        title_actions();
                        _window.req_redraw();
                    }
                }

                void title_hover(std::optional<elt::pt> pos) {
                    const std::string tag = pos ? std::string(_title_ui.tag_at(*pos)) : std::string{};
                    if (tag != _title_hot) {
                        _title_hot = tag;
                        title_event("hover", tag);
                    }
                    if (_title_ui.hover(pos))
                        _window.req_redraw();
                }

                void blur_title() {
                    if (_title_press) {
                        _title_ui.pointer(ui::ptr_phase::cancel, {});
                        _title_press = false;
                    }
                    _title_swallow = false;
                    if (_title_focus || _title_menu) {
                        _title_ui.focus(false);
                        title_event("blur");
                    }
                    _title_focus = false;
                }

                bool title_pointer(const ev::ptr &event, elt::pt pos) {
                    const bool in_bar = pos._y >= 0 && pos._y < workbar && _full.contains(pos);
                    const bool owns = in_bar || _title_menu || _title_press || _title_swallow;
                    title_hover(owns ? std::optional{pos} : std::nullopt);
                    if (!owns) {
                        if (event._phase == ev::ptr_phase::down)
                            blur_title();
                        return false;
                    }
                    preview_hover(std::nullopt);
                    if (event._btn != ev::btn::none && event._btn != ev::btn::left)
                        return true;
                    using phase = ev::ptr_phase;
                    if (event._phase == phase::down) {
                        // A click outside an open popup dismisses it without going through to the preview.
                        if (_title_menu && !_title_ui.bounds("title-menu").value_or(elt::rect{}).contains(pos)) {
                            title_event("outside");
                            _title_swallow = true;
                            return true;
                        }
                        _title_focus = true;
                        _title_ui.focus(true);
                        _title_press = true;
                        _search_focus = false;
                        _tree_focus = false;
                    }
                    if (_title_swallow) {
                        if (event._phase == phase::up)
                            _title_swallow = false;
                        return true;
                    }
                    if (_title_press) {
                        const auto step = event._phase == phase::down ? ui::ptr_phase::down
                                          : event._phase == phase::up ? ui::ptr_phase::up
                                                                      : ui::ptr_phase::move;
                        if (step == ui::ptr_phase::up)
                            _title_press = false;
                        _title_ui.pointer(step, pos);
                        title_actions();
                        _window.req_redraw();
                    }
                    return true;
                }

                bool title_key(const core::input::key_event &input) {
                    if (!_title_focus)
                        return false;
                    if (_title_menu) {
                        // Also works when the keyboard shortcut opened the menu before any button was focused.
                        if (input._phase == core::input::key_phase::down) {
                            using enum key_code;
                            const std::string_view key = input._code == up       ? "ArrowUp"
                                                         : input._code == down   ? "ArrowDown"
                                                         : input._code == home   ? "Home"
                                                         : input._code == end    ? "End"
                                                         : input._code == enter  ? "Enter"
                                                         : input._code == space  ? " "
                                                         : input._code == escape ? "Escape"
                                                         : input._code == tab    ? "Tab"
                                                                                 : "";
                            if (!key.empty() && !(input._repeat && (input._code == enter || input._code == space)))
                                title_event("menu-key", key);
                            if (input._code == tab) {
                                _title_ui.key(input);
                                title_actions();
                                _window.req_redraw();
                            }
                        }
                        return true;
                    }
                    if (_title_ui.key(input)) {
                        title_actions();
                        _window.req_redraw();
                        return true;
                    }
                    return false;
                }

                std::optional<elt::rect> bounds(inspect_id id) const {
                    std::optional<elt::rect> result;
                    std::vector<inspect_id> pending{id};
                    while (!pending.empty()) {
                        const auto key = pending.back();
                        pending.pop_back();
                        const auto &item = _nodes.at(key);
                        if (item._native) {
                            const auto entry = _native_bounds.find(*item._native);
                            if (entry != _native_bounds.end() && !entry->second._bounds.empty()) {
                                const auto r = entry->second._bounds;
                                if (result)
                                    result = elt::rect{std::min(result->_left, r._left), std::min(result->_top, r._top),
                                                       std::max(result->_right, r._right),
                                                       std::max(result->_bottom, r._bottom)};
                                else
                                    result = r;
                            }
                        } else
                            pending.insert(pending.end(), item._children.begin(), item._children.end());
                    }
                    return result;
                }

                // A Fragment/multi-root component has a union for selection but no single CSS box.
                const ui::arranged_ctrl *box_metrics(inspect_id id) const {
                    if (auto native = property_target(id)) {
                        const auto found = _native_bounds.find(*native);
                        if (found != _native_bounds.end())
                            return &found->second;
                    }
                    return nullptr;
                }

                std::string box_json(inspect_id id) const {
                    const auto *box = box_metrics(id);
                    if (!box)
                        return "null";
                    const auto edges = [](elt::rect r) {
                        return "[" + std::to_string(r._left) + "," + std::to_string(r._top) + "," +
                               std::to_string(r._right) + "," + std::to_string(r._bottom) + "]";
                    };
                    return "{\"marginBox\":" + edges(box->_margin_box) + ",\"outer\":" + edges(box->_bounds) +
                           ",\"paddingBox\":" + edges(box->_padding_box) + ",\"content\":" + edges(box->_content_box) +
                           "}";
                }

                void draw_overlay(gfx::painter &p) const {
                    if (_hover && _hover != _selected)
                        if (const auto area = bounds(*_hover))
                            dashed_box(p, workbench_rect(*area), _preview, cyan);
                    if (!_selected)
                        return;
                    const auto id = *_selected;
                    const auto area = bounds(id);
                    if (!area)
                        return;
                    const auto r = workbench_rect(*area);
                    int radius = 0;
                    if (const auto node = property_target(id))
                        if (const auto *control = ui::as_ui_ctrl(_host->uitree().control(*node)))
                            radius =
                                gfx::unscale_coord(gfx::scale_coord(control->style()._radius, render_scale()), _scale);
                    outline_box(p, r, radius, accent);
                    if (box_model_hover(_pointer))
                        if (const auto *box = box_metrics(id);
                            box && !box->_content_box.empty() && box->_content_box != box->_bounds)
                            p.stroke_rect(workbench_rect(box->_content_box), amber);
                    const auto name = std::string_view(_nodes.at(id)._name);
                    const auto size = std::to_string(area->width()) + " × " + std::to_string(area->height());
                    const auto width = [&](std::string_view text) {
                        return _window.measure_text(text, code, _scale)._size._w;
                    };
                    constexpr int tag_padding = 8, tag_gap = 4, tag_height = 20;
                    const int size_width = width(size);
                    const int w = std::min(_preview.width(), width(name) + size_width + 2 * tag_padding + tag_gap);
                    const auto canvas = workbench_rect(_viewport);
                    const int x = std::clamp(std::max(canvas._left + 4, r._left), _preview._left, _preview._right - w);
                    const int y = std::max(canvas._top + 4, r._top - 22);
                    const elt::rect chip{x, y, x + w, y + tag_height};
                    round_bands(chip, 2, [&](elt::rect band) {
                        p.fill(band, accent);
                    });
                    const int split = std::max(x + tag_padding, chip._right - tag_padding - size_width);
                    caption(p, {x + tag_padding, y, split - tag_gap, chip._bottom}, name, paper, code);
                    caption(p, {split, y, chip._right - tag_padding, chip._bottom}, size, tag_dimensions, code,
                            gfx::text_align::right);
                }

                std::array<elt::rect, 3> ui_scale_buttons() const {
                    const auto card = workbench_rect(_viewport);
                    constexpr int width = 32, height = 26, gap = 4, margin = 12;
                    int left = card._right + margin;
                    if (left + width > _preview._right - margin)
                        left = card._left - margin - width;
                    if (left < _preview._left + margin)
                        return {};
                    const int top = card._top + 12;
                    return {elt::rect{left, top, left + width, top + height},
                            elt::rect{left, top + height + gap, left + width, top + 2 * height + gap},
                            elt::rect{left, top + 2 * (height + gap), left + width, top + 3 * height + 2 * gap}};
                }

                std::optional<int> ui_scale_button_at(elt::pt pos) const {
                    const auto buttons = ui_scale_buttons();
                    for (int i = 0; i < static_cast<int>(buttons.size()); ++i)
                        if (buttons[static_cast<std::size_t>(i)].contains(pos))
                            return i;
                    return {};
                }

                void draw_ui_scale(gfx::painter &p) const {
                    if (_preview.empty())
                        return;
                    const auto buttons = ui_scale_buttons();
                    if (buttons[0].empty())
                        return;
                    const auto value = std::to_string(static_cast<int>(std::lround(_window.ui_scale() * 100.0f))) + "%";
                    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
                        const auto &button = buttons[static_cast<std::size_t>(i)];
                        const bool pressed = _ui_scale_press && *_ui_scale_press == i;
                        round_bands(button, 4, [&](elt::rect band) {
                            p.fill(band, pressed ? choice : panel);
                        });
                        p.stroke_rect(button, line, 1);
                        caption(p, button, i == 0 ? "−" : i == 1 ? value : "+", ink, code,
                                gfx::text_align::center);
                    }
                }

#include "elements_members.inc"

                std::string node_label(node_id id) const {
                    return "#" + std::to_string(static_cast<std::uint64_t>(id));
                }

#include "styles_members.inc"

                std::vector<std::pair<std::string_view, std::string>> computed_rows(inspect_id id) const {
                    std::vector<std::pair<std::string_view, std::string>> rows;
                    const auto area = bounds(id);
                    const auto native = property_target(id);
                    if (native) {
                        const auto &tree = _host->uitree();
                        if (tree.inspect(*native)) {
                            const auto kind = kind_name(tree, *native);
                            if (kind == "column" || kind == "row")
                                rows.emplace_back("flexDirection", std::string(kind));
                            if (const auto *grid = dynamic_cast<const ui::grid *>(_host->uitree().control(*native)))
                                rows.emplace_back("columns", std::to_string(grid->columns()));
                            if (const auto *object = ui::as_ui_ctrl(_host->uitree().control(*native)))
                                rows.emplace_back("borderWidth", std::to_string(object->style()._border_width) + " dp");
                            rows.emplace_back("C++ Render Node", std::string(kind) + " (" + node_label(*native) + ")");
                        }
                    }
                    if (area) {
                        rows.emplace_back("width / height", dims(area->width(), area->height()) + " dp");
                        const auto px = [&](int dp) {
                            return gfx::scale_coord(dp, render_scale());
                        };
                        rows.emplace_back(
                            "Rendered pixels",
                            dims(px(area->_right) - px(area->_left), px(area->_bottom) - px(area->_top)) + " px");
                    }
                    rows.emplace_back("DPI / Scale", std::string(dpi_labels[_dpi_index]));
                    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(_layout_duration).count();
                    rows.emplace_back("Layout Pass", std::to_string(us) + " us");
                    return rows;
                }

                void draw_status(gfx::painter &p) const {
                    const int x = _panel._left;
                    const int top = std::max(workbar, _full._bottom - footer_h);
                    p.fill({x, top, _full._right, _full._bottom}, panel);
                    p.fill({x, top, _full._right, top + 1}, line);
                    const auto pigment = _status_error ? error : _host ? green : muted;
                    p.fill({x + 10, top + 10, x + 15, top + 15}, pigment);
                    const auto hint = _pick ? "Click a control   Esc Cancel" : "F12 Elements";
                    const auto status =
                        _status.empty() ? std::string_view{"Waiting for React bundle"} : std::string_view{_status};
                    caption(p, {x + 22, top, _full._right - 152, _full._bottom}, status, pigment, small);
                    caption(p, {_full._right - 180, top, _full._right - 14, _full._bottom}, hint, muted, small,
                            gfx::text_align::right);
                }

                wnd &_window;
                titlebar_layout &_header;
                std::string _title_metrics, _title_hot;
                device_header _device_header;
                float _metrics_scale{};
                std::filesystem::path _measured_bundle;
                std::filesystem::path _input, _bundle;
                std::unique_ptr<runtime::react_host> _host, _jsx_pending;
                std::unique_ptr<jsx_builder> _jsx;
                clock::time_point _jsx_poll{}, _jsx_mount_deadline{};
                bool _building{};
                std::map<std::pair<node_id, std::string>, core::prop_value> _disabled_overrides;
                std::string _style_error;
                std::uint64_t _style_ack{};
                int _style_offset{};
                std::pair<std::string, std::string> _style_indicators{{}, "null"};
                bool _style_keyboard{}, _style_capture{}, _style_focus{}, _scroll_to_picker{}, _focus_picker{};
                std::string _status;
                ui_root _title_ui, _elements_ui, _styles_ui;
                std::vector<tree_row> _rows;
                std::vector<inspect_id> _roots;
                std::unordered_map<inspect_id, inspect_node> _nodes;
                std::unordered_map<node_id, inspect_id> _native_nodes;
                std::unordered_map<node_id, ui::arranged_ctrl> _native_bounds;
                std::optional<inspect_id> _selected, _source_node;
                std::uint64_t _elements_epoch{};
                std::array<int, 3> _source_site{};
                int _source_first{1}, _source_column{};
                bool _elements_press{};
                std::string _search;
                std::optional<elt::rect> _layout_area;
                elt::rect _full{}, _preview{}, _panel{}, _tree{}, _details{}, _viewport{};
                std::unordered_map<inspect_id, bool> _branches;
                std::optional<inspect_id> _hover;
                std::optional<color_session> _color;
                std::string _preferred_color_format{"HEX"};
                std::vector<color_label> _labels;
                std::vector<std::string> _tool_actions;
                float _scale{1}, _render_scale{}, _wheel_rows{};
                std::uint64_t _scene_epoch{}, _sample_serial{};
                std::uint64_t _layout_rev{}, _tree_rev{}, _inspect_rev{};
                int _scroll{}, _details_top{}, _footer{}, _preferred_panel{600}, _preferred_stage_height{};
                std::size_t _width_index{}, _dpi_index{};
                std::chrono::steady_clock::duration _layout_duration{};
                bool _title_menu{}, _title_focus{}, _title_press{}, _title_swallow{}, _stacked{};
                std::optional<elt::pt> _pointer;
                std::optional<int> _ui_scale_press;
                elt::pt _pan{}, _pan_base{};
                std::optional<elt::pt> _pan_start;
                pane _pane{pane::styles};
                std::optional<elt::pt> _panel_press;
                bool _react{}, _tree_pending{true}, _search_focus{}, _open{true}, _pick{}, _preview_press{}, _failed{},
                    _status_error{}, _tree_focus{}, _split_drag{};
        };
    }  // namespace

    int run(const std::filesystem::path &bundle) {
        titlebar_layout header;
        wnd *current = nullptr;
        wnd window(ui::wnd_decor::custom,
                   {{},
                    [&](elt::ptf pos) {
                        if (!current)
                            return ui::wnd_hit::client;
                        return workbench_hit(*current, pos, header);
                    }},
                   {1280, 800});
        current = &window;
        window.set_title("Elate Viewer");
        inspector viewer(window, header, bundle);
        auto pointer = window.on<ev::ptr>([&](const auto &e) {
            viewer.pointer(e);
        });
        auto sample = window.on<ev::screen_pick>([&](const auto &e) {
            viewer.sample_result(e);
        });
        auto leave = window.on<ev::ptr_leave>([&](const auto &) {
            viewer.pointer_leave();
        });
        auto wheel = window.on<ev::wheel>([&](const auto &e) {
            viewer.wheel(e);
        });
        auto key = window.on<ev::key>([&](const auto &e) {
            viewer.key(e);
        });
        auto focus = window.on<ev::focus>([&](const auto &e) {
            viewer.focus(e._focused);
        });
        window.show();
        return runtime::run_desktop(window, {[&] {
                                                 return viewer.delay();
                                             },
                                             [&] {
                                                 viewer.tasks();
                                             },
                                             [&](auto &p, auto area) {
                                                 viewer.draw(p, area);
                                             }});
    }
}  // namespace elt::viewer
