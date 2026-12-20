cmake_minimum_required(VERSION 3.24)
project(Weather VERSION 0.1.0 LANGUAGES CXX OBJCXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    message(FATAL_ERROR "Weather requires macOS and Metal")
endif()

find_package(ZLIB REQUIRED)
include(cmake/Dependencies.cmake)
include(cmake/Shaders.cmake)

add_library(weather_core STATIC
    src/gpu/performance.cpp
    src/simulation/atmosphere.cpp
    src/simulation/terrain_file.cpp
    src/simulation/weather_presets.mm
    src/simulation/multigrid.cpp
    src/simulation/weather_step.cpp)
target_compile_features(weather_core PUBLIC cxx_std_20)
target_include_directories(weather_core PUBLIC src)
target_include_directories(weather_core SYSTEM PUBLIC "${metal_cpp_SOURCE_DIR}")
target_compile_definitions(weather_core PUBLIC
    WEATHER_PROFILE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/weather-profiles" WEATHER_TERRAIN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/terrain" WEATHER_SHADER_LIBRARY="${shader_library}")
target_link_libraries(weather_core PUBLIC ZLIB::ZLIB "-framework Metal" "-framework QuartzCore" "-framework Foundation")
add_dependencies(weather_core weather_shaders)

add_executable(weather
    src/main.mm
    src/gpu/metal.cpp
    src/app/application.cpp
    src/app/terrain_menu.mm
    src/ui/profile_actions.mm
    src/rendering/lake_ray_queue.cpp
    src/rendering/pipelines.cpp
    src/rendering/renderer.cpp
    src/rendering/terrain_mesh.cpp
    src/ui/profile_editor.mm
    src/ui/panels.mm
    src/ui/mac_menu.mm
    src/ui/performance_panel.mm)
set_source_files_properties(src/ui/profile_actions.mm src/simulation/weather_presets.mm src/main.mm src/app/terrain_menu.mm src/ui/mac_menu.mm src/ui/profile_editor.mm src/ui/panels.mm src/ui/performance_panel.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_compile_definitions(weather PRIVATE WEATHER_VERSION="${PROJECT_VERSION}" WEATHER_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(weather PROPERTIES OUTPUT_NAME "${PROJECT_NAME}")
target_link_libraries(weather PRIVATE "-framework AppKit" "-framework UniformTypeIdentifiers" weather_core)

add_executable(weather_check tests/weather_check.cpp src/gpu/metal.cpp)
target_link_libraries(weather_check PRIVATE weather_core)

foreach(target weather_core weather weather_check)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wshadow)
endforeach()

enable_testing()
# Editors parse each shader independently of the include order in weather.metal.
add_test(NAME shader_includes COMMAND xcrun -sdk macosx metal -fsyntax-only ${shader_sources})
add_test(NAME simulation COMMAND weather_check)
add_test(NAME environments COMMAND weather_check --environments)
add_test(NAME render_frame COMMAND weather --single-frame --no-focus)

# Collect DWARF from the executable and static libraries into portable macOS symbols.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    foreach(target weather_core weather weather_check)
        target_compile_options(${target} PRIVATE -O0 -g -fstandalone-debug)
    endforeach()
    foreach(target weather weather_check)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND xcrun dsymutil "$<TARGET_FILE:${target}>" -o "$<TARGET_FILE:${target}>.dSYM"
            VERBATIM)
    endforeach()
endif()
