cmake_minimum_required(VERSION 3.15)
project(grep VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(grep
    grep.cpp
    grep_utils.cpp
    grep_json.cpp
    grep_options.cpp
    grep_evaluator.cpp
    grep_search.cpp
    grep_pcre.cpp
    grep_pipeline.cpp
    grep_app.cpp
)

if(WIN32)
    target_link_libraries(grep PRIVATE wbemuuid ole32 oleaut32 advapi32)
endif()
