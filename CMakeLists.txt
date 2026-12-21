# Builds every plugin in this repo:  cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
# (each plugin folder can also be built on its own the same way)
cmake_minimum_required(VERSION 3.22)
project(AudioPlugins VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
option(PLUGINS_INSTALL_AFTER_BUILD "Copy built plugins into the system plugin folders" ON)

# pick what to build:  -DBUILD_VOXCHAIN=OFF  etc.
option(BUILD_VOXCHAIN  "Build VoxChain (vocal chain)"        ON)
option(BUILD_PERCFORGE "Build PercForge (drum synth)"        ON)
option(BUILD_PEDALFORGE "Build PedalForge (guitar pedals)"   ON)
option(BUILD_SYNTHFORGE "Build SynthForge (instruments)"     ON)
option(BUILD_MASTERFORGE "Build MasterForge (mastering suite)" ON)
option(FORGE_SCREENSHOTS "Build the editor screenshot tools (tools/screenshots)" OFF)

# JUCE once, for all plugins
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON
)
FetchContent_MakeAvailable(JUCE)

# Memory: a JUCE compile takes about 1 GB and an LTO link several GB, so "-j$(nproc)" on a many-core machine
# can run out of RAM. With Ninja, cap them however many jobs are asked for (override: -DFORGE_COMPILE_JOBS=...).
set(FORGE_COMPILE_JOBS 8 CACHE STRING "Most compiles at once (Ninja)")
set(FORGE_LINK_JOBS 2 CACHE STRING "Most links at once (Ninja)")
set_property(GLOBAL APPEND PROPERTY JOB_POOLS forge_compile=${FORGE_COMPILE_JOBS} forge_link=${FORGE_LINK_JOBS})
set(CMAKE_JOB_POOL_COMPILE forge_compile)
set(CMAKE_JOB_POOL_LINK forge_link)

if(BUILD_VOXCHAIN)
    add_subdirectory(VoxChain)
endif()
if(BUILD_PERCFORGE)
    add_subdirectory(PercForge)
endif()
if(BUILD_PEDALFORGE)
    add_subdirectory(PedalForge)
endif()
if(BUILD_SYNTHFORGE)
    add_subdirectory(SynthForge)
endif()
if(BUILD_MASTERFORGE)
    add_subdirectory(MasterForge)
endif()
if(FORGE_SCREENSHOTS)
    add_subdirectory(tools/screenshots)
endif()
