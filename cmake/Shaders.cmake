set(shader_library "${CMAKE_CURRENT_BINARY_DIR}/sky.metallib")
file(GLOB_RECURSE shader_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.metal")
set(metal_flags -DWEATHER_WIDTH=${WEATHER_WIDTH})
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    list(APPEND metal_flags -O0 -g -frecord-sources)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    list(APPEND metal_flags -O3)
endif()

add_custom_command(OUTPUT "${shader_library}"
    COMMAND xcrun -sdk macosx metal ${metal_flags} -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/weather.metal" -o weather.air
    COMMAND xcrun -sdk macosx metallib weather.air -o "${shader_library}"
    BYPRODUCTS weather.air
    DEPENDS "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_BINARY_DIR}/CMakeCache.txt" ${shader_sources} src/simulation/weather_parameters.h src/ui/overlay_palette.h
    VERBATIM)
add_custom_target(weather_shaders DEPENDS "${shader_library}")
