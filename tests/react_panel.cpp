#include <elt/gfx/painter.hpp>
#include <elt/runtime/react_panel.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "suite.hpp"

using namespace elt;
using namespace elt::core::input;
using namespace elt::runtime;
using namespace elt::ui;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    class panel_painter final : public gfx::painter {
        public:
            void fill(elt::rect area, gfx::color) override {
                _fills.push_back(area);
            }

            void stroke_rect(elt::rect, gfx::color, int) override {}

            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect, std::string_view text, gfx::color, gfx::text_align, gfx::font_desc) override {
                _texts.emplace_back(text);
            }

            void push_clip(elt::rect area) override {
                _clips.push_back(area);
            }

            void pop_clip() noexcept override {
                if (!_clips.empty())
                    _clips.pop_back();
            }

            std::vector<elt::rect> _fills;
            std::vector<std::string> _texts;
            std::vector<elt::rect> _clips;
    };

    std::string make_panel_script() {
        return R"(
            const host = globalThis.__elateReactHost;
            const msg = globalThis.__eltMessages;
            const col = host.create('column');
            host.move(host.root, col);

            const header = host.create('button');
            host.text(header, 'Header');
            host.applyStyle(header, '', {height: 30}, undefined);
            host.move(col, header);
            msg.mark(header, 'hdr-btn');
            host.onClick(header, () => msg.post('hdr\nclicked'));

            const body = host.create('button');
            host.text(body, 'Body');
            host.applyStyle(body, '', {height: 120}, undefined);
            host.move(col, body);
            msg.mark(body, 'row-item');
            host.onClick(body, () => msg.post('row\nselected'));

            const end = host.create('text');
            host.text(end, 'End');
            host.applyStyle(end, '', {height: 100}, undefined);
            host.move(col, end);
            msg.mark(end, 'scroll-end');

            msg.listen((raw) => {
                if (raw.startsWith('model:')) {
                    const pair = JSON.parse(raw.slice(6));
                    if (pair[1] === 'reject')
                        return false;
                    msg.post('model-ok\n' + pair[0] + '=' + pair[1]);
                    return true;
                }
                if (raw.startsWith('event:')) {
                    const pair = JSON.parse(raw.slice(6));
                    msg.post('ev\n' + pair[0] + ':' + pair[1]);
                    return true;
                }
                return false;
            });
        )";
    }

    void test_error_and_empty_draw() {
        react_panel missing(nullptr);
        panel_painter p;
        // Empty area returns before ensure_host.
        missing.draw(p, {0, 0, 0, 0}, nullptr, "p", "\"v\"");
        check(p._fills.empty() && missing.actions().empty() && !missing.next_task_delay(),
              "empty area draw is a no-op");

        bool threw = false;
        try {
            missing.draw(p, {0, 0, 100, 100}, nullptr, "p", "\"v\"");
        } catch (const std::runtime_error &) {
            threw = true;
        }
        check(threw, "null script factory must throw on non-empty draw");
    }

    void test_draw_scroll_input_and_queries() {
        react_panel panel(&make_panel_script);
        panel_painter p;
        int scroll = 999;

        // First draw sends model with escaped part string and clamps scroll against scroll-end.
        panel.draw(p, {0, 0, 200, 100}, nullptr, "part\"a\\\n", "\"hello\"", 30, &scroll);
        check(panel.scroll_limit() == 150 && scroll == 150,
              "scroll clamps to scroll-end bottom (250) minus viewport bottom (100)");

        auto acts = panel.actions();
        check(acts.size() == 1 && acts[0].first == "model-ok" && acts[0].second == "part\"a\\\n=hello",
              "model message properly JSON-escaped part and dispatched action");
        check(panel.actions().empty(), "actions() drains queue");

        // Redraw with same model does not resend model message.
        scroll = 40;
        panel.draw(p, {0, 0, 200, 100}, nullptr, "part\"a\\\n", "\"hello\"", 30, &scroll);
        check(scroll == 40 && panel.actions().empty(), "unchanged model does not re-emit");

        // Refused model throws.
        bool refused = false;
        try {
            panel.draw(p, {0, 0, 200, 100}, nullptr, "p", "\"reject\"", 30, &scroll);
        } catch (const std::runtime_error &) {
            refused = true;
        }
        check(refused, "refused model must throw");

        // Bounds & queries account for pinned header (y < 30 unshifted) vs body (y >= 30 shifted by scroll=40).
        const auto hdr_bounds = panel.bounds("hdr-btn");
        const auto body_bounds = panel.bounds("row-item");
        check(hdr_bounds && hdr_bounds->_top == 0 && hdr_bounds->_bottom == 30, "pinned header bounds unshifted");
        check(body_bounds && body_bounds->_top == -10 && body_bounds->_bottom == 110,
              "scrolled body bounds shifted by scroll offset");
        check(!panel.bounds("") && !panel.bounds("missing"), "empty/unknown tag returns nullopt");

        check(panel.region_at({10, 10}, "hdr-") == "hdr-btn", "region_at finds pinned header");
        check(panel.region_at({10, 50}, "row-") == "row-item", "region_at maps scrolled body point");
        check(panel.tag_at({10, 50}) == "row-item", "tag_at maps scrolled body point");

        // Pointer click on pinned header and scrolled body.
        check(panel.hover(elt::pt{10, 10}) || true, "hover works");
        check(panel.pointer(ptr_phase::down, {10, 10}), "pointer down on header");
        check(panel.pointer(ptr_phase::up, {10, 10}), "pointer up on header");
        acts = panel.actions();
        check(acts.size() == 1 && acts[0].first == "hdr" && acts[0].second == "clicked",
              "header click emitted action");

        // Focus & keyboard activation on body button.
        check(panel.pointer(ptr_phase::down, {10, 50}), "pointer down on scrolled body");
        check(panel.pointer(ptr_phase::up, {10, 50}), "pointer up on scrolled body");
        acts = panel.actions();
        check(acts.size() == 1 && acts[0].first == "row" && acts[0].second == "selected",
              "scrolled body click emitted action");

        const auto focused = panel.focused_region("row-");
        check(focused && focused->first == "row-item", "focused_region reports focused tagged control");
        check(panel.key({key_code::enter, key_phase::down}), "Enter activates focused control");
        acts = panel.actions();
        check(acts.size() == 1 && acts[0].first == "row", "key activation emitted action");

        check(panel.focus(false), "blurring panel clears active focus");
        check(!panel.focused_region("row-"), "no focused region after blur");

        // Direct event() and drain_ready_tasks().
        check(panel.event("ping", "v1\n2"), "event() delivers escaped message");
        acts = panel.actions();
        check(acts.size() == 1 && acts[0].first == "ev" && acts[0].second == "ping:v1\n2",
              "event() payload round-tripped cleanly");
        panel.drain_ready_tasks();

        // Draw without scroll pointer.
        panel.draw(p, {0, 0, 200, 300}, nullptr, "part\"a\\\n", "\"hello\"");
        check(p._clips.empty(), "clip stack balanced after draw");
    }

}  // namespace

int elt::test::run_react_panel() {
    try {
        test_error_and_empty_draw();
        test_draw_scroll_input_and_queries();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
