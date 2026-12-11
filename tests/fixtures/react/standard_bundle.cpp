#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "js/engine.hpp"
#include "suite.hpp"

int elt::test::run_standard_bundle(const char *path) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return 1;
        const std::string script((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        elt::js::runtime runtime;
        elt::js::context context(runtime);
        context.evaluate(script);
        context.evaluate(
            "if (nativeBundleProof !== 'live,cycle,scope,alias,shadow' || typeof __elateReactHost !== "
            "'undefined' || typeof elt !== 'undefined') throw Error('bare bundle proof failed');");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
