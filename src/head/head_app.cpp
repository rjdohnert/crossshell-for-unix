#include "head_app.hpp"

#include "head_engine.hpp"
#include "head_options.hpp"

#include <iostream>
#include <utility>

int HeadApp::run(int argc, char* argv[]) {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    HeadOptions options;
    if (!HeadOptions::parse(argc, argv, options)) return 1;
    HeadEngine engine(std::move(options));
    return engine.execute();
}
