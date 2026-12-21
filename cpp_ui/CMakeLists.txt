cmake_minimum_required(VERSION 3.20)
project(VelvetDive LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.9)
FetchContent_Declare(nlohmann_json GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3)
FetchContent_MakeAvailable(imgui nlohmann_json)
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC d3d11 dxgi dwmapi)
set(RUST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../rust_core/target/release")
set(RUST_LIB "${RUST_DIR}/velvet_core.dll.lib")
if(NOT EXISTS "${RUST_LIB}")
    set(RUST_LIB "${RUST_DIR}/velvet_core.lib")
endif()
add_executable(VelvetDive WIN32 src/main.cpp)
target_include_directories(VelvetDive PRIVATE src "${CMAKE_CURRENT_SOURCE_DIR}/../include")
target_compile_definitions(VelvetDive PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS NOMINMAX)
target_link_libraries(VelvetDive PRIVATE imgui_lib nlohmann_json::nlohmann_json "${RUST_LIB}"
    gdiplus gdi32 user32 shell32 ole32 dwmapi)
if(MSVC)
    target_compile_options(VelvetDive PRIVATE /O2 /EHsc /utf-8)
endif()
add_custom_command(TARGET VelvetDive POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RUST_DIR}/velvet_core.dll" "$<TARGET_FILE_DIR:VelvetDive>/velvet_core.dll")