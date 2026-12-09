cmake_minimum_required(VERSION 3.21)
project(Dropocalypse LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(APP_VERSION "0.0.0-dev" CACHE STRING "Version shown in the app")

include(FetchContent)
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.6.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(stb
    URL https://github.com/nothings/stb/archive/9600522de53973336fa033a289858a4354cbb04c.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
# GLFW is built in (static) so the AppImage works on X11 and Wayland without a system GLFW.
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND ON CACHE BOOL "" FORCE)
set(GLFW_BUILD_X11 ON CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    URL https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(imgui stb glfw)

find_package(OpenGL REQUIRED)
find_package(CURL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse libpulse-simple)
find_package(Threads REQUIRED)

add_executable(dropocalypse
    src/main.cpp
    src/audio.cpp
    ../shared/core/audio_analysis.cpp
    ../shared/core/log.cpp
    src/renderer.cpp
    src/logo.cpp
    src/recorder.cpp
    src/milkdrop_host.cpp
    ../shared/remote/remote_server.cpp
    ../shared/remote/logo_background.cpp ../shared/remote/logo_gif.cpp
    ../shared/remote/rt_ring.cpp
    ../shared/remote/qrcodegen.c
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
# shared/core holds the platform-free logic both apps use (audio analysis, styles, layout rules).
# windows/src supplies the Dear ImGui UI pieces and generated tables the Linux UI shares.
target_include_directories(dropocalypse PRIVATE src ${CMAKE_CURRENT_SOURCE_DIR}/../shared/core ${CMAKE_CURRENT_SOURCE_DIR}/../windows/src ${CMAKE_CURRENT_SOURCE_DIR}/../shared/remote ${CMAKE_CURRENT_SOURCE_DIR}/../shared/remote/include ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${stb_SOURCE_DIR})
target_compile_definitions(dropocalypse PRIVATE APP_VERSION_STR="${APP_VERSION}")
target_compile_options(dropocalypse PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wno-unused-function -Wno-missing-field-initializers>)
target_link_libraries(dropocalypse PRIVATE glfw OpenGL::GL CURL::libcurl PkgConfig::PULSE Threads::Threads ${CMAKE_DL_LIBS})

# Unit tests for the shared update / auto-cycle / layout rules (same file the Windows build runs).
add_executable(dropocalypse_tests ../windows/tests/core_logic_test.cpp)
target_include_directories(dropocalypse_tests PRIVATE ../shared/core)
# Shared core: audio analysis, keyboard shortcuts, logging.
add_executable(shared_core_tests ../shared/core/tests/shared_core_test.cpp ../shared/core/audio_analysis.cpp ../shared/core/log.cpp)
target_include_directories(shared_core_tests PRIVATE ../shared/core)
target_link_libraries(shared_core_tests PRIVATE Threads::Threads)
add_executable(remote_server_tests ../shared/remote/tests/remote_server_test.cpp
    ../shared/remote/remote_server.cpp ../shared/remote/logo_background.cpp ../shared/remote/logo_gif.cpp ../shared/remote/qrcodegen.c)
target_include_directories(remote_server_tests PRIVATE ../shared/remote ../shared/remote/include)
target_link_libraries(remote_server_tests PRIVATE Threads::Threads)

install(TARGETS dropocalypse RUNTIME DESTINATION bin)
install(FILES dropocalypse.desktop DESTINATION share/applications)
install(FILES dropocalypse.png DESTINATION share/icons/hicolor/256x256/apps)
