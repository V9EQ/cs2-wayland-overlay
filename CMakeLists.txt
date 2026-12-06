cmake_minimum_required(VERSION 3.20)
project(cs2_wayland_overlay VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"
    OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Waygate targets native x86-64 Linux CS2.")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL REQUIRED sdl3>=3.2)
pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client>=1.20)

add_library(cs2_wayland_overlay SHARED src/bridge.cpp src/cursor.cpp src/x11.cpp)
set_target_properties(cs2_wayland_overlay PROPERTIES CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES)
target_compile_features(cs2_wayland_overlay PRIVATE cxx_std_17)
target_compile_options(cs2_wayland_overlay PRIVATE -Wall -Wextra -Wformat=2 -fno-exceptions -fno-rtti)
target_include_directories(cs2_wayland_overlay PRIVATE ${SDL_INCLUDE_DIRS})
# Resolve SDL from the game's runtime. Linking a host libSDL3 here can load a second copy.
target_link_libraries(cs2_wayland_overlay PRIVATE PkgConfig::X11 PkgConfig::WAYLAND ${CMAKE_DL_LIBS})

option(WAYGATE_EARLY_VULKAN "Build a Vulkan instance layer for early window registration" ON)
set(layer_manifest "${CMAKE_CURRENT_BINARY_DIR}/implicit_layer.d/waygate.json")
if(WAYGATE_EARLY_VULKAN)
    find_path(WAYGATE_VULKAN_INCLUDE_DIR vulkan/vk_layer.h)
    if(NOT WAYGATE_VULKAN_INCLUDE_DIR)
        include(FetchContent)
        if(POLICY CMP0135)
            cmake_policy(SET CMP0135 NEW)
        endif()
        FetchContent_Declare(waygate_vk_headers
            URL https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/6802bb4733b63ed5efd3adb308a6c885ef180ea1
            URL_HASH SHA256=9044fbb356160e43201dc2094acb44c8a906722a63a35f48fc0f051579db9bb6
            SOURCE_SUBDIR waygate-headers-only)
        FetchContent_MakeAvailable(waygate_vk_headers)
        set(WAYGATE_VULKAN_INCLUDE_DIR "${waygate_vk_headers_SOURCE_DIR}/include")
    endif()
    target_sources(cs2_wayland_overlay PRIVATE src/vulkan_bootstrap.cpp)
    target_include_directories(cs2_wayland_overlay PRIVATE ${WAYGATE_VULKAN_INCLUDE_DIR})
    configure_file(src/waygate.json.in "${layer_manifest}" @ONLY)
else()
    file(REMOVE "${layer_manifest}")
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(overlay_route_test tests/route.cpp)
    target_compile_features(overlay_route_test PRIVATE cxx_std_17)
    target_compile_options(overlay_route_test PRIVATE -Wall -Wextra)
    target_include_directories(overlay_route_test PRIVATE src)
    add_test(NAME input-routing COMMAND overlay_route_test)

    add_library(waygate_fake_renderer SHARED tests/fake_renderer.cpp)
    target_link_libraries(waygate_fake_renderer PRIVATE PkgConfig::X11 ${CMAKE_DL_LIBS})
    add_executable(waygate_x11_queue_test tests/x11_queue.cpp src/x11.cpp)
    target_compile_features(waygate_x11_queue_test PRIVATE cxx_std_17)
    target_include_directories(waygate_x11_queue_test PRIVATE src ${SDL_INCLUDE_DIRS})
    target_link_libraries(waygate_x11_queue_test PRIVATE PkgConfig::X11 ${CMAKE_DL_LIBS})
    add_test(NAME x11-private-queue COMMAND waygate_x11_queue_test $<TARGET_FILE:waygate_fake_renderer>)
    set_tests_properties(x11-private-queue PROPERTIES SKIP_RETURN_CODE 77)

    # Run the preload against a local fixture, never the real game or client.
    add_library(waygate_fake_steam SHARED tests/fake_steam.cpp)
    target_compile_features(waygate_fake_steam PRIVATE cxx_std_17)
    set_target_properties(waygate_fake_steam PROPERTIES OUTPUT_NAME steam_api
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture")
    add_executable(waygate_fake_game tests/fake_game.cpp)
    set_target_properties(waygate_fake_game PROPERTIES OUTPUT_NAME cs2
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture")
    target_link_libraries(waygate_fake_game PRIVATE waygate_fake_steam)
    set(preload_test ${CMAKE_COMMAND} -E env
        "WAYGATE_ENABLE=1" "LD_PRELOAD=$<TARGET_FILE:cs2_wayland_overlay>")
    add_test(NAME steam-callback-forwarding COMMAND ${preload_test} WAYGATE_ALLOW_UNRESTRICTED=0
        $<TARGET_FILE:waygate_fake_game> --expect-callback -insecure)
    add_test(NAME offline-gate COMMAND ${preload_test} WAYGATE_ALLOW_UNRESTRICTED=0
        $<TARGET_FILE:waygate_fake_game> --expect-pass-through -insecure-extra)
    add_test(NAME unrestricted-opt-in COMMAND ${preload_test} WAYGATE_ALLOW_UNRESTRICTED=1
        $<TARGET_FILE:waygate_fake_game> --expect-callback --expect-no-insecure)

    function(add_waygate_launcher_test name mode)
        set(mode_flag)
        if(NOT mode STREQUAL "default")
            set(mode_flag "--${mode}")
        endif()
        add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -E env
            "WAYGATE_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
            "WAYGATE_LOG=${CMAKE_CURRENT_BINARY_DIR}/${name}.log" WAYGATE_ALLOW_UNRESTRICTED=1
            bash "${CMAKE_CURRENT_SOURCE_DIR}/launch.sh" ${mode_flag} --
            $<TARGET_FILE:waygate_fake_game> --expect-callback ${ARGN})
    endfunction()
    add_waygate_launcher_test(launcher-default default
        --expect-offline-mode --expect-insecure +exec autoexec.cfg)
    add_waygate_launcher_test(launcher-insecure-with-flag insecure
        --expect-offline-mode --expect-insecure -insecure +exec autoexec.cfg)
    add_waygate_launcher_test(launcher-unrestricted unrestricted
        --expect-unrestricted-mode --expect-no-insecure +exec autoexec.cfg)
    add_waygate_launcher_test(launcher-unrestricted-keeps-flag unrestricted
        --expect-unrestricted-mode --expect-insecure -insecure +exec autoexec.cfg)

    if(WAYGATE_EARLY_VULKAN)
        add_executable(waygate_vulkan_test tests/vulkan_layer.cpp)
        target_compile_features(waygate_vulkan_test PRIVATE cxx_std_17)
        target_compile_options(waygate_vulkan_test PRIVATE -Wall -Wextra)
        target_include_directories(waygate_vulkan_test PRIVATE ${WAYGATE_VULKAN_INCLUDE_DIR})
        target_link_libraries(waygate_vulkan_test PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME vulkan-instance-chain COMMAND waygate_vulkan_test $<TARGET_FILE:cs2_wayland_overlay>)
    endif()
endif()
