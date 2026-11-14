cmake_minimum_required(VERSION 3.15)
project(head VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(head
    head.cpp
    head_app.cpp
    head_engine.cpp
    head_options.cpp
    head_reporter.cpp
)
