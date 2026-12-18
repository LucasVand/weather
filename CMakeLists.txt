cmake_minimum_required(VERSION 3.24)
project(Weather LANGUAGES CXX OBJCXX)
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
add_custom_command(OUTPUT "${shader_library}"
    COMMAND xcrun -sdk macosx metal -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/sky.metal" -o sky.air
    COMMAND xcrun -sdk macosx metal -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/air.metal" -o air.air
    COMMAND xcrun -sdk macosx metallib sky.air air.air -o "${shader_library}"
    BYPRODUCTS sky.air air.air DEPENDS shaders/sky.metal shaders/air.metal VERBATIM)
add_executable(weather src/main.cpp src/settings_window.cpp src/toolbar.mm "${shader_library}")
set_source_files_properties(src/toolbar.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_compile_features(weather PRIVATE cxx_std_20)
target_compile_definitions(weather PRIVATE SKY_LIBRARY="${shader_library}")
target_include_directories(weather SYSTEM PRIVATE "${metal_cpp_SOURCE_DIR}")
target_link_libraries(weather PRIVATE weather_ui SDL3::SDL3 "-framework AppKit" "-framework Metal" "-framework QuartzCore" "-framework Foundation")
