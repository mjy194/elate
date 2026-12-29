#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "color_editor_state.hpp"
#include "elements_controller.hpp"
#include "inspection_tree.hpp"
#include "panel_action.hpp"
#include "preview_session.hpp"
#include "source_view_controller.hpp"
#include "styles_controller.hpp"
#include "suite.hpp"

using namespace elt;
using namespace elt::runtime;
using namespace elt::ui;
using namespace elt::viewer;

namespace {

    namespace fs = std::filesystem;
    using namespace std::chrono_literals;

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    struct fake_surface {
            bool _hover_changed{};
            bool _pointer_handled{};
            int _hover_calls{};
            int _pointer_calls{};
            ptr_phase _last_phase{};

            bool hover(std::optional<elt::pt>) {
                ++_hover_calls;
                return _hover_changed;
            }

            bool pointer(ptr_phase phase, elt::pt = {}) {
                ++_pointer_calls;
                _last_phase = phase;
                return _pointer_handled;
            }
    };

    void populate_react_host(react_host &host) {
        host.enable_inspection();
        host.evaluate(R"(
            const host = globalThis.__elateReactHost;
            const col = host.create('column');
            const btn = host.create('button');
            host.text(btn, 'Save Changes');
            host.setProps(col, {padding: 12, gap: 6});
            host.move(host.root, col);
            host.move(col, btn);

            const insp = globalThis.__elateInspector;
            const fileId = insp.source('App.jsx', 'line1\nexport function App() {\n  return <button>Save</button>;\n}\n');
            insp.begin();
            insp.row(1, 0, 'App', undefined, {mode: '"edit"'}, fileId, 2, 1);
            insp.row(2, 1, 'column', col, {padding: '12'}, fileId, 2, 10);
            insp.row(3, 2, 'button', btn, {tone: '"primary"'}, fileId, 3, 10);
            insp.end();
        )");
    }

    void test_panel_action_and_elements_controller() {
        // Pure action parsing.
        check(!parse_elements_action("back", "2:", 3), "mismatched epoch rejected");
        check(parse_elements_action("back", "3:", 3)->_kind == elements_action::kind::back, "back parsed");
        check(parse_elements_action("search", "3:", 3)->_kind == elements_action::kind::search, "search parsed");
        check(parse_elements_action("pick", "3:", 3)->_kind == elements_action::kind::pick, "pick parsed");
        const auto sel = parse_elements_action("select", "3:42", 3);
        check(sel && sel->_kind == elements_action::kind::select && sel->_id == 42, "select id parsed");
        check(!parse_elements_action("select", "3:42x", 3), "trailing garbage rejected");
        check(!parse_elements_action("unknown", "3:1", 3), "unknown action rejected");

        const auto st_act = parse_styles_action("set", "tok\npadding\n8", "tok");
        check(st_act && st_act->_command == "set" && st_act->_argument == "padding\n8", "styles action parsed");
        check(!parse_styles_action("set", "wrong\npadding\n8", "tok"), "wrong styles token rejected");
        check(!parse_styles_action("set", "no-newline", "tok"), "missing newline rejected");

        // Inspection tree: legacy native mode first, then React Fiber mode.
        react_host host;
        host.evaluate(R"(
            const host = globalThis.__elateReactHost;
            const col = host.create('column');
            const txt = host.create('text');
            host.text(txt, 'Legacy');
            host.move(host.root, col);
            host.move(col, txt);
        )");
        elements_controller elements;
        check(!elements.refresh(host) && !elements.tree().react() && elements.rows().size() == 3,
              "legacy native tree populates inspection_tree and rows");

        // Switch to React Fiber mode.
        react_host react;
        populate_react_host(react);
        check(elements.refresh(react) && elements.tree().react(), "refresh detects switch to React mode");
        check(elements.tree().roots().size() == 1 && elements.tree().nodes().size() == 3,
              "React inspection_tree builds 3 nodes under 1 root");
        check(elements.tree().native_id(static_cast<inspect_id>(3)).has_value(), "native_id resolves button node");
        // Expanded React tree has opening + closing tags for non-leaf nodes (App, column) + leaf button = 5 rows.
        check(elements.rows().size() == 5, "expanded React tree includes closing tag rows");

        // Collapse column (id=2) and rebuild.
        elements.toggle(static_cast<inspect_id>(2), 1);
        check(!elements.branch_expanded(static_cast<inspect_id>(2), 1), "toggle collapses branch");
        elements.rebuild_rows(react, false);
        check(elements.rows().size() == 3, "collapsed column hides button and column closing tag");
        elements.expand_ancestors(static_cast<inspect_id>(3));
        check(elements.branch_expanded(static_cast<inspect_id>(2), 1), "expand_ancestors re-expands parent");

        // Search filters case-insensitively across tag, prop, and native text.
        elements.search() = "save changes";
        elements.rebuild_rows(react, false);
        check(elements.rows().size() == 3, "search retains matching leaf and its ancestor chain");
        elements.search().clear();
        elements.rebuild_rows(react, true);
        check(elements.rows().empty(), "committing clears rendered rows");

        // elements_panel_controller::dispatch filters unknown nodes and blocks node actions while committing.
        elements_panel_controller panel_ctrl;
        std::vector<elements_action> handled;
        panel_ctrl.dispatch({{"back", "5:"}, {"select", "5:3"}, {"select", "5:999"}}, 5, elements, true,
                            [&](const elements_action &act) {
                                handled.push_back(act);
                            });
        check(handled.size() == 1 && handled[0]._kind == elements_action::kind::back,
              "while committing, only non-node actions dispatch");
        handled.clear();
        panel_ctrl.dispatch({{"select", "5:3"}, {"branch", "5:2"}, {"source", "5:3"}, {"select", "5:999"}}, 5, elements,
                            false, [&](const elements_action &act) {
                                handled.push_back(act);
                            });
        check(handled.size() == 3, "valid node actions dispatch and unknown node is ignored");

        // Pointer routing helper on elements_controller.
        fake_surface surf{true, true, 0, 0, {}};
        int presses = 0, moves = 0, afters = 0, redraws = 0;
        check(!elements.pointer(
                  ptr_phase::down, {5, 5}, false, false, surf,
                  [&] {
                      ++presses;
                  },
                  [&] {
                      ++moves;
                  },
                  [&] {
                      ++afters;
                  },
                  [&] {
                      ++redraws;
                  }),
              "outside press when not pressed returns false");
        check(elements.pointer(
                  ptr_phase::down, {5, 5}, true, false, surf,
                  [&] {
                      ++presses;
                  },
                  [&] {
                      ++moves;
                  },
                  [&] {
                      ++afters;
                  },
                  [&] {
                      ++redraws;
                  }) &&
                  elements.pressed() && presses == 1 && redraws == 1,
              "inside press sets pressed and triggers callbacks");
        elements.cancel_press();
        check(!elements.pressed(), "cancel_press clears pressed");
        elements.set_tab_focus(true);
        check(elements.tab_focus(), "tab_focus round-trip");
        elements.clear();
        check(elements.rows().empty() && elements.search().empty(), "clear resets elements_controller");
    }

    void test_styles_controller() {
        // Static parse & format helpers.
        check(std::get<bool>(*styles_controller::parse({{}, "enabled", "true", core::prop_kind::boolean})) == true,
              "parse boolean true");
        check(!styles_controller::parse({{}, "enabled", "maybe", core::prop_kind::boolean}), "invalid boolean");
        check(std::get<int>(*styles_controller::parse({{}, "padding", "8", core::prop_kind::spacing})) == 8,
              "uniform spacing parses to int");
        check(std::holds_alternative<elt::insets>(
                  *styles_controller::parse({{}, "padding", "4 8 12 16", core::prop_kind::spacing})),
              "non-uniform spacing parses to insets");
        check(std::get<elt::color>(*styles_controller::parse({{}, "color", "ff0000", core::prop_kind::color})) ==
                  elt::color{255, 0, 0, 255},
              "6-digit hex without # parses to color");
        check(std::get<int>(*styles_controller::parse({{}, "textAlign", "center", core::prop_kind::integer})) == 1,
              "textAlign enum string parses");
        check(!styles_controller::parse({{}, "textAlign", "justify", core::prop_kind::integer}),
              "invalid textAlign rejected");
        check(std::get<int>(*styles_controller::parse({{}, "gap", "14", core::prop_kind::integer})) == 14,
              "integer parses");
        check(std::get<double>(*styles_controller::parse({{}, "value", "0.5", core::prop_kind::number})) == 0.5,
              "number parses");
        check(!styles_controller::parse({{}, "value", "nan", core::prop_kind::number}), "NaN number rejected");

        runtime::live_property align_prop{"textAlign", core::prop_kind::integer, 2, false, true, false, true};
        check(styles_controller::property_text(align_prop) == "right" && styles_controller::displayed_prop(align_prop),
              "property_text formats textAlign and displayed_prop detects authored");

        // Live apply() and styles_panel_controller::dispatch().
        react_host host;
        populate_react_host(host);
        inspection_tree tree;
        tree.refresh(host);
        const auto col_id = *tree.native_id(static_cast<inspect_id>(2));

        styles_controller styles;
        bool color_opened = false;
        const auto open_color = [&](core::node_id, const runtime::live_property &) {
            color_opened = true;
        };

        check(styles.apply("set", "gap\n20", host, col_id, open_color) && styles.error().empty() && styles.ack() == 1,
              "valid live prop set succeeds and increments ack");
        check(styles.apply("set", "gap\nnotanint", host, col_id, open_color) && !styles.error().empty() &&
                  styles.ack() == 1,
              "invalid live prop records error without incrementing ack");
        check(styles.apply("overrideToggle", "gap", host, col_id, open_color) &&
                  styles.disabled_overrides().size() == 1,
              "overrideToggle disables active override and saves value");
        check(styles.apply("overrideToggle", "gap", host, col_id, open_color) && styles.disabled_overrides().empty(),
              "second overrideToggle restores saved override");
        check(styles.apply("overrideDelete", "gap", host, col_id, open_color), "overrideDelete resets override");
        check(styles.apply("color", "backgroundColor", host, col_id, open_color) && color_opened,
              "color command invokes open_color callback");
        check(styles.apply("reset", "", host, col_id, open_color) && styles.ack() == 2,
              "reset clears overrides and increments ack");
        check(!styles.apply("set", "nonexistentProp\n1", host, col_id, open_color),
              "unknown property returns false");

        styles_panel_controller panel;
        std::string active_tab;
        panel.dispatch({{"tab", "t1\nComputed"}, {"set", "t1\ngap\n18"}}, "t1", &host, col_id, false, styles,
                       open_color, [&](std::string_view tab) {
                           active_tab = std::string(tab);
                       });
        check(active_tab == "Computed" && styles.ack() == 3, "styles_panel_controller dispatches tab and edit");

        // Root node guard prevents editing host.root().
        panel.dispatch({{"set", "t1\ngap\n99"}}, "t1", &host, host.root(), false, styles, open_color,
                       [&](std::string_view) {});
        check(styles.ack() == 3, "root node edits are ignored");

        styles.clear();
        check(styles.ack() == 0 && styles.disabled_overrides().empty(), "clear resets styles_controller");
    }

    void test_source_view_and_color_editor_state() {
        react_host host;
        populate_react_host(host);
        inspection_tree tree;
        tree.refresh(host);

        source_view_controller src;
        const auto btn = static_cast<inspect_id>(3);
        check(!src.open(tree, host, btn, static_cast<inspect_id>(2), 400, 200),
              "open rejects mismatched selected id");
        check(src.open(tree, host, btn, btn, 400, 200) && src.node() == btn, "open succeeds for node with source");
        check(src.rows(232) == 10, "rows computes visible line count");
        src.move(tree, host, btn, 100, 1000, 232);
        check(src.first() == 1 && src.column() > 0, "move clamps line and column to file bounds");
        src.validate(tree, host, btn, 400, 232);
        check(src.node() == btn, "validate keeps source open when location is unchanged");
        src.validate(tree, host, std::nullopt, 400, 232);
        check(!src.node(), "validate closes source view when selection clears");

        color_editor_state editor;
        check(editor._preferred_color_format == "HEX" && !editor._color.has_value(),
              "color_editor_state defaults to HEX with no active session");
        sample_guard guard{7, 2, core::node_id{11}};
        check(guard.matches(7, 2, core::node_id{11}), "exact sample_guard match succeeds");
        check(!guard.matches(0, 2, core::node_id{11}), "request 0 never matches");
        check(!guard.matches(8, 2, core::node_id{11}), "stale request rejected");
        check(!guard.matches(7, 3, core::node_id{11}), "stale epoch rejected");
        check(!guard.matches(7, 2, core::node_id{12}), "wrong target rejected");
    }

    void test_preview_session() {
        // Empty path load returns empty update.
        preview_session empty_session({});
        const auto empty_up = empty_session.load();
        check(!empty_up._host && empty_up._error.empty() && !empty_up._building && !empty_session.next_poll(),
              "empty preview_session is inert");

        // Temporary directory for JS bundle and JSX source tests.
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto dir = fs::temp_directory_path() / ("elate-preview-session-" + std::to_string(stamp));
        fs::create_directory(dir);
        struct cleanup {
                fs::path _dir;

                ~cleanup() {
                    std::error_code ec;
                    fs::remove_all(_dir, ec);
                }
        } guard{dir};

        // Plain JS bundle loads synchronously.
        const auto js_file = dir / "bundle.js";
        {
            std::ofstream out(js_file, std::ios::binary);
            out << "const h = globalThis.__elateReactHost; const t = h.create('text'); h.text(t, 'Loaded'); "
                   "h.move(h.root, t);";
        }
        preview_session js_session(js_file);
        const auto js_up = js_session.load();
        check(js_up._host && !js_up._building && js_up._error.empty(), "JS bundle loads synchronously into react_host");

        // JSX source builds asynchronously and mounts via poll().
        const auto jsx_file = dir / "App.jsx";
        {
            std::ofstream out(jsx_file, std::ios::binary);
            out << "import {render} from 'elate/react'; render(<text>FromJSX</text>);";
        }
        preview_session jsx_session(jsx_file);
        const auto jsx_start = jsx_session.load();
        check(!jsx_start._host && jsx_start._building && jsx_session.next_poll().has_value(),
              "JSX load enters building state with poll scheduled");

        preview_session::update mounted;
        const auto deadline = std::chrono::steady_clock::now() + 7s;
        while (std::chrono::steady_clock::now() < deadline) {
            mounted = jsx_session.poll();
            if (mounted._host || !mounted._error.empty())
                break;
            std::this_thread::sleep_for(25ms);
        }
        check(mounted._host && mounted._error.empty(), "JSX preview_session compiled and mounted host");
    }

}  // namespace

int elt::test::run_viewer_controllers() {
    try {
        test_panel_action_and_elements_controller();
        test_styles_controller();
        test_source_view_and_color_editor_state();
        test_preview_session();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
