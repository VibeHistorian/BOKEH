cmake_minimum_required(VERSION 3.22)

project(BOKEH VERSION 0.1.0 LANGUAGES C CXX)

if(MINGW)
    message(FATAL_ERROR "JUCE requires an MSVC-compatible Windows toolchain. Select Visual Studio in CLion's CMake profile.")
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 654bdbc7a9db0dae90849b44abe91f339e9f0768 # JUCE 9.0.6
)
FetchContent_MakeAvailable(JUCE)

add_subdirectory(src)
