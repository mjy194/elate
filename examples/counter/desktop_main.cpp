#include <elt/wnd.hpp>
#include <exception>
#include <iostream>
#include <stdexcept>

#include "counter_bundle.inc"
#include "counter_test.hpp"

namespace {

    int run_counter(std::string_view bundle) {
        auto wnd = elt::wnd::create(bundle);
        wnd.show();
        return elt::run(wnd);
    }

}  // namespace

int counter_main(int argc, char **argv) {
    try {
        const std::string_view bundle(elate_counter_bundle, sizeof elate_counter_bundle);
        std::string_view mode, test;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (test.empty() && (arg == "--self-test" || arg == "--backend-self-test"))
                test = arg;
            else if (mode.empty() && (arg == "--system" || arg == "--none"))
                mode = arg;
            else
                throw std::invalid_argument("Usage: elate_counter [--system|--none] [--self-test]");
        }
        if (test == "--backend-self-test")
            return test_counter_backend(bundle, mode);
        if (test == "--self-test")
            return test_counter_wnd(bundle, mode);
        if (mode.empty())
            return run_counter(bundle);

        // Demo-only override; normal applications specify decorations in <Window>.
        std::string source = mode == "--system" ? "globalThis.elateDemoDecorations='system';\n"
                                                : "globalThis.elateDemoDecorations='none';\n";
        source.append(bundle);
        return run_counter(source);
    } catch (const std::exception &error) {
        std::cerr << "Elate: " << error.what() << '\n';
        return 1;
    }
}
