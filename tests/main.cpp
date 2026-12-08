#include <iostream>
#include <string_view>

#include "suite.hpp"

namespace {
    struct test_case {
            std::string_view _name;
            int (*_run)();
    };

    constexpr test_case cases[] = {
        {"elate.core.uitree", elt::test::run_uitree},     {"elate.core.counter", elt::test::run_counter},
        {"elate.core.events", elt::test::run_events},     {"elate.core.prop_registry", elt::test::run_prop_registry},
        {"elate.ui.ctrl", elt::test::run_ctrl},           {"elate.ui.frame", elt::test::run_frame},
        {"elate.runtime.uiloop", elt::test::run_uiloop},  {"elate.gfx.display_list", elt::test::run_display_list},
        {"elate.ui.wnd_event", elt::test::run_wnd_event}, {"elate.core.typed_event", elt::test::run_typed_event},
        {"elate.core.geom", elt::test::run_geom},
    };
}  // namespace

int main(int argc, char **argv) {
#ifdef ELATE_TEST_REACT
    if (argc == 2 && std::string_view(argv[1]) == "elate.react.js_embedding")
        return elt::test::run_js_embedding();
    if (argc == 3 && std::string_view(argv[1]) == "elate.react.counter")
        return elt::test::run_react_counter(argv[2]);
#endif
#ifdef ELATE_TEST_DESKTOP
    if (argc == 3 && std::string_view(argv[1]) == "desktop-counter")
        return elt::test::run_desktop_counter(argv[2]);
#endif
    if (argc == 2) {
        const std::string_view name = argv[1];
        for (const auto &test : cases)
            if (test._name == name)
                return test._run();
    }

    std::cerr << "Usage: elt_tests <test-name>\nAvailable tests:\n";
    for (const auto &test : cases)
        std::cerr << "  " << test._name << '\n';
    return 2;
}
