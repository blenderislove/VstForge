# Screenshot tool: one small program per plugin that opens the plugin's editor in memory (no window, no screen),
# clicks buttons by their text, lets it run and saves pictures. Off by default:
#   cmake -B build -DFORGE_SCREENSHOTS=ON && cmake --build build --target PercForge_Shot
#   build/tools/screenshots/PercForge_Shot size:1500x900 click:Grooves wait:800 shot:docs/screenshots/x.jpg
foreach(plug VoxChain PercForge PedalForge SynthForge MasterForge)
    if(TARGET ${plug})
        add_executable(${plug}_Shot Shot.cpp)
        # the plugin's own shared code (its editor, processor and the JUCE modules it was built with)
        target_link_libraries(${plug}_Shot PRIVATE ${plug})
        target_include_directories(${plug}_Shot PRIVATE $<TARGET_PROPERTY:${plug},INCLUDE_DIRECTORIES>)
        target_compile_definitions(${plug}_Shot PRIVATE $<TARGET_PROPERTY:${plug},COMPILE_DEFINITIONS>)
        target_compile_options(${plug}_Shot PRIVATE $<TARGET_PROPERTY:${plug},COMPILE_OPTIONS>)
        target_link_options(${plug}_Shot PRIVATE $<TARGET_PROPERTY:${plug},LINK_OPTIONS>)
    endif()
endforeach()
