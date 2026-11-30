cmake_minimum_required(VERSION 3.24)
project(ToolpathPreviewBenchQt LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui GuiPrivate ShaderTools)

qt_add_executable(toolpath_bench_qt
    src/main.cpp src/preview_file.cpp src/residency.cpp src/segment_renderer.cpp src/slicer_process.cpp src/scenarios.cpp)
# QRhi 的头在 GuiPrivate 里（QRhi 不提供二进制兼容保证，架构决策 §4.1 已记录）。
target_link_libraries(toolpath_bench_qt PRIVATE Qt6::Core Qt6::Gui Qt6::GuiPrivate)
qt_add_shaders(toolpath_bench_qt "shaders" PREFIX "/" BASE shaders GLSL "330" HLSL 50 MSL 12
    FILES shaders/segment.vert shaders/segment.frag)
