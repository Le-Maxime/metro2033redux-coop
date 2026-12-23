cmake_minimum_required(VERSION 3.20)
project(metro2033redux_coop LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# MinHook (BSD-2-Clause, see third_party/minhook/LICENSE.txt)
add_library(minhook STATIC
    third_party/minhook/buffer.c third_party/minhook/hook.c
    third_party/minhook/trampoline.c third_party/minhook/hde/hde64.c)
target_include_directories(minhook PUBLIC third_party/minhook)

# Dear ImGui (MIT, see third_party/imgui/LICENSE.txt and VERSION.txt): draws the in-game menu
add_library(imgui STATIC
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp third_party/imgui/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC third_party/imgui)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS
    IMGUI_DISABLE_WIN32_DEFAULT_CLIPBOARD_FUNCTIONS IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)

# The DLL injected into metro.exe
add_library(metro_coop SHARED src/dllmain.cpp src/engine.cpp src/lan.cpp src/logger.cpp src/steam.cpp src/ui.cpp)
target_link_libraries(metro_coop PRIVATE minhook imgui user32 ws2_32)

# Self-check: cmake --build build --config Release --target lan_test, then run build\Release\lan_test.exe
add_executable(lan_test EXCLUDE_FROM_ALL tests/lan_test.cpp src/logger.cpp)
target_link_libraries(lan_test PRIVATE ws2_32)

# Steam for two copies on one PC, and the self-check of the lobby code: build both, then run build\Release\steam_test.exe
add_library(steam_mock SHARED EXCLUDE_FROM_ALL tests/steam_mock.cpp)
target_link_libraries(steam_mock PRIVATE ws2_32)
add_executable(steam_test EXCLUDE_FROM_ALL tests/steam_test.cpp src/logger.cpp)
target_link_libraries(steam_test PRIVATE minhook ws2_32)

# Launches metro.exe with the single-instance check patched in memory, and injects the DLL
add_executable(injector injector/injector.cpp)

# What players start; goes into <game dir>\metro_coop\ next to metro_coop.dll
add_executable(MetroCoopLauncher WIN32 injector/launcher.cpp)
target_link_libraries(MetroCoopLauncher PRIVATE bcrypt)
