set(shader_library "${CMAKE_CURRENT_BINARY_DIR}/sky.metallib")
file(GLOB_RECURSE shader_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.metal")
file(GLOB_RECURSE shader_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.h")
set(metal_flags)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(APPEND metal_flags -O0 -g -frecord-sources)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    list(APPEND metal_flags -O3)
endif()

add_custom_command(OUTPUT "${shader_library}"
    COMMAND xcrun -sdk macosx metal ${metal_flags} -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/weather.metal" -o weather.air
    COMMAND xcrun -sdk macosx metallib weather.air -o "${shader_library}"
    BYPRODUCTS weather.air
    DEPENDS "${CMAKE_CURRENT_LIST_FILE}" ${shader_sources} ${shader_headers}
            src/simulation/weather_parameters.h src/simulation/condensation.h src/ui/overlay_palette.h
    VERBATIM)
add_custom_target(weather_shaders DEPENDS "${shader_library}")
