cmake_minimum_required(VERSION 3.28)
project(GriffinPowerMateNative VERSION 0.1.0 LANGUAGES CXX)

option(POWERMATE_BUILD_TESTS "Build portable core regression tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(powermate_core STATIC
    engine/src/core/gesture.cpp
)
target_include_directories(powermate_core PUBLIC engine/include)
target_compile_features(powermate_core PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(powermate_core PRIVATE /W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus)
    set_property(TARGET powermate_core PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    target_compile_options(powermate_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
endif()

if(WIN32)
    include(FetchContent)
    # nlohmann/json 3.12.0 upstream release archive. The digest is pinned and
    # checked by CMake; no moving branch or unverified DLL is downloaded.
    FetchContent_Declare(
        nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(nlohmann_json)

    add_executable(powermate-engine WIN32
        engine/src/windows/main.cpp
        engine/src/windows/usb_winusb.cpp
        engine/src/windows/audio_wasapi.cpp
        engine/src/windows/actions_win32.cpp
        engine/src/windows/config_store.cpp
    )
    target_include_directories(powermate-engine PRIVATE engine/include)
    target_link_libraries(powermate-engine PRIVATE
        powermate_core
        nlohmann_json::nlohmann_json
        setupapi
        winusb
        ole32
        uuid
        shell32
        user32
        advapi32
    )
    target_compile_definitions(powermate-engine PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    set_property(TARGET powermate-engine PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(powermate-engine PRIVATE /W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /guard:cf)
    target_link_options(powermate-engine PRIVATE /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /CETCOMPAT)
    set_target_properties(powermate-engine PROPERTIES OUTPUT_NAME "powermate-engine")
else()
    message(STATUS "Windows sidecar skipped: WinUSB and WASAPI require the Windows SDK.")
endif()

if(POWERMATE_BUILD_TESTS)
    enable_testing()
    add_executable(gesture_tests engine/tests/gesture_tests.cpp)
    target_link_libraries(gesture_tests PRIVATE powermate_core)
    if(MSVC)
        set_property(TARGET gesture_tests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    add_test(NAME gesture_regressions COMMAND gesture_tests)
endif()
