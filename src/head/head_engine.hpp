#ifndef CROSSSHELL_HEAD_ENGINE_HPP
#define CROSSSHELL_HEAD_ENGINE_HPP

#include "head_options.hpp"

#include <iosfwd>
#include <string>

class HeadEngine {
public:
    explicit HeadEngine(HeadOptions options);
    int execute();
    static bool stream(std::istream& input, long long limit, bool use_bytes, std::ostream& output);
private:
    HeadOptions m_options;
};

#endif
