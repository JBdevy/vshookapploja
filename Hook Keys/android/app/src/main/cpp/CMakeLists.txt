cmake_minimum_required(VERSION 3.22.1)

project(HookKeysNative LANGUAGES C CXX)

set(HOOK_KEYS_ENGINE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../../native-engine")
set(HOOK_KEYS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${HOOK_KEYS_ENGINE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/hook-keys-engine")

# LAME 3.100 (o mesmo do CatLive) para exportar as gravações do Rec em MP3 320.
set(BRONZE_LAME_ROOT "${HOOK_KEYS_ENGINE_ROOT}/third_party/lame")
set(BRONZE_LAME_SOURCES bitstream encoder fft gain_analysis id3tag lame newmdct presets
    psymodel quantize quantize_pvt reservoir set_get tables takehiro util vbrquantize VbrTag version)
list(TRANSFORM BRONZE_LAME_SOURCES PREPEND "${BRONZE_LAME_ROOT}/")
list(TRANSFORM BRONZE_LAME_SOURCES APPEND ".c")
add_library(bronze_lame STATIC ${BRONZE_LAME_SOURCES})
target_include_directories(bronze_lame PUBLIC "${BRONZE_LAME_ROOT}")
target_compile_definitions(bronze_lame PRIVATE HAVE_CONFIG_H)
target_compile_options(bronze_lame PRIVATE -w)

add_library(hook_keys_native SHARED HookKeysNativeBridge.cpp AndroidTrackDecoder.cpp)
target_compile_features(hook_keys_native PRIVATE cxx_std_17)
target_link_libraries(hook_keys_native PRIVATE hook_keys_engine bronze_lame aaudio mediandk log android)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(hook_keys_native PRIVATE -Wall -Wextra -Wpedantic)
endif()
