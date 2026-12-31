#include <exception>
#include <iostream>

#include "counter_bundle.inc"
#include "counter_test.hpp"
#include "suite.hpp"

int elt::test::run_desktop_counter(std::string_view mode) {
    try {
        if (mode == "multi")
            return test_multi_window();
        if (mode.starts_with("multi:"))
            return test_multi_window(mode.substr(6));
        std::string bundle;
        for (const auto part : counter_bundle_parts)
            bundle += part;
        if (mode == "backend")
            return test_counter_backend(bundle, {});
        if (mode == "system")
            return test_counter_wnd(bundle, "--system");
        if (mode == "none")
            return test_counter_wnd(bundle, "--none");
        if (mode == "custom")
            return test_counter_wnd(bundle, {});
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "Elate desktop fixture: " << error.what() << '\n';
        return 1;
    }
}
