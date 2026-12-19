cmake_minimum_required(VERSION 3.24)
project(Weather LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    message(FATAL_ERROR "Weather requires macOS and Metal")
endif()
find_package(SDL3 CONFIG REQUIRED)
include(FetchContent)
FetchContent_Declare(metal_cpp
    URL https://developer.apple.com/metal/cpp/files/metal-cpp_macOS15.2_iOS18.2.zip
    URL_HASH SHA256=3437e4abfbd3d45217f34772ef3502f31ba3358e5fb6ac9d0ca952a047bcfe25)
FetchContent_MakeAvailable(metal_cpp)

FetchContent_Declare(imgui
    URL https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.92.5
    URL_HASH SHA256=0eb50fe9aeba1a51f96b5843c7f630a32ed2e9362d693c61b87e4fa870cf826d)
FetchContent_MakeAvailable(imgui)
add_library(weather_ui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(weather_ui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_features(weather_ui PRIVATE cxx_std_20)
target_link_libraries(weather_ui PUBLIC SDL3::SDL3)

set(shader_library "${CMAKE_CURRENT_BINARY_DIR}/sky.metallib")
set(metal_flags)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(APPEND metal_flags -O0 -g -frecord-sources)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    list(APPEND metal_flags -O3)
endif()

add_custom_command(OUTPUT "${shader_library}"
    COMMAND xcrun -sdk macosx metal ${metal_flags} -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.metal" -o sky.air
    COMMAND xcrun -sdk macosx metal ${metal_flags} -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/air.metal" -o air.air
    COMMAND xcrun -sdk macosx metallib sky.air air.air -o "${shader_library}"
    BYPRODUCTS sky.air air.air DEPENDS shaders/water.metal shaders/sun.metal shaders/sky.metal shaders/air.metal shaders/weather.metal shaders/terrain.metal shaders/liquid.metal src/weather_parameters.h VERBATIM)
add_custom_target(weather_shaders DEPENDS "${shader_library}")
add_executable(weather src/main.cpp src/settings_window.cpp src/toolbar.cpp)
add_executable(weather_check tests/weather_check.cpp)
target_include_directories(weather_check PRIVATE src)
foreach(target weather weather_check)
    add_dependencies(${target} weather_shaders)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE SKY_LIBRARY="${shader_library}")
    target_include_directories(${target} SYSTEM PRIVATE "${metal_cpp_SOURCE_DIR}")
    target_link_libraries(${target} PRIVATE "-framework Metal" "-framework QuartzCore" "-framework Foundation")
endforeach()
target_link_libraries(weather PRIVATE weather_ui SDL3::SDL3)

enable_testing()
add_test(NAME simulation COMMAND weather_check)
add_test(NAME render_frame COMMAND weather --single-frame --no-focus)

# Collect DWARF from the executable and static libraries into portable macOS symbols.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    foreach(target weather_ui weather weather_check)
        target_compile_options(${target} PRIVATE -O0 -g -fstandalone-debug)
    endforeach()
    foreach(target weather weather_check)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND xcrun dsymutil "$<TARGET_FILE:${target}>" -o "$<TARGET_FILE:${target}>.dSYM"
            VERBATIM)
    endforeach()
endif()
