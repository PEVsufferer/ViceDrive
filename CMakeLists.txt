# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)

project(ViceDrive VERSION 1.2.2 LANGUAGES C CXX)

# One version source: project(VERSION) (+ prerelease suffix) -> build/gen/version.h, used by code, version.rc and packaging.
set(VICEDRIVE_VERSION_SUFFIX "")
configure_file(src/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/gen/version.h" @ONLY)
include_directories("${CMAKE_CURRENT_BINARY_DIR}/gen")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Enforce static MSVC runtime (/MT in Release, /MTd in Debug) across all targets
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        v1.3.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(minhook)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.93.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui_core STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp"
)

target_include_directories(imgui_core PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
)

add_library(imgui_dx12 STATIC
    "${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp"
)
target_link_libraries(imgui_dx12 PUBLIC imgui_core)

# Pure logic (config, dash, telemetry reads, stations/playlists/spectrum, car sync): shared by the .asi and the unit tests.
add_library(vicedrive_core STATIC
    src/config.h
    src/config.cpp
    src/drive.h
    src/drive.cpp
    src/media.h
    src/media.cpp
    src/telemetry.h
    src/telemetry.cpp
)
target_include_directories(vicedrive_core PUBLIC src)
target_compile_definitions(vicedrive_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

add_library(ViceDrive SHARED
    src/dllmain.cpp
    src/telemetry_native.h
    src/telemetry_native.cpp
    src/rage/vise_sdk.h
    src/rage/fault_guard.h
    src/rage/fault_guard.cpp
    src/rage/inline_hook.h
    src/rage/inline_hook.cpp
    src/rage/script_scheduler.h
    src/rage/rage_runtime.h
    src/rage/rage_runtime.cpp
    src/spotify.h
    src/spotify.cpp
    src/radio.h
    src/radio.cpp
    src/input.h
    src/input.cpp
    src/overlay.h
    src/overlay.cpp
    src/dxgi_hook.h
    src/dxgi_hook.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/gen/version.h
    src/version.rc
)

set_target_properties(ViceDrive PROPERTIES
    OUTPUT_NAME "ViceDrive"
    PREFIX ""
    SUFFIX ".asi"
)

target_include_directories(ViceDrive PRIVATE third_party/vise)

if(MSVC)
    target_compile_options(vicedrive_core PRIVATE /W4 /WX /permissive- /EHsc)
    target_compile_options(ViceDrive PRIVATE /W4 /WX /permissive- /EHsc /utf-8)
    # Loaded at process start: don't pull Direct3D or Media Foundation in before the host does.
    target_link_options(ViceDrive PRIVATE /DELAYLOAD:d3d12.dll /DELAYLOAD:dxgi.dll /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:mmdevapi.dll)
endif()

target_link_libraries(ViceDrive PRIVATE
    vicedrive_core
    minhook
    imgui_dx12
    d3d12.lib
    dxgi.lib
    dxguid.lib
    advapi32.lib
    ole32.lib
    mfplat.lib
    mfreadwrite.lib
    mfuuid.lib
    mmdevapi.lib
    runtimeobject.lib
    delayimp.lib
)

enable_testing()
add_executable(asi_load_test tests/asi_load_test.cpp)
target_include_directories(asi_load_test PRIVATE third_party/vise)
add_executable(vicedrive_tests tests/vicedrive_tests.cpp)
target_link_libraries(vicedrive_tests PRIVATE vicedrive_core)
if(MSVC)
    target_compile_options(asi_load_test PRIVATE /W4 /WX /permissive- /EHsc)
    target_compile_options(vicedrive_tests PRIVATE /W4 /WX /permissive- /EHsc)
endif()
add_dependencies(asi_load_test ViceDrive)
add_test(NAME asi_load COMMAND asi_load_test $<TARGET_FILE:ViceDrive>)
add_test(NAME vicedrive_tests COMMAND vicedrive_tests)
