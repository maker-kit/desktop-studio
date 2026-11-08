cmake_minimum_required(VERSION 3.24)

project(CavoStudio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CAVO_BUILD_TESTS "Build Cavo Studio tests" ON)
get_filename_component(CAVO_IOT_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../iot-kit/sdk" ABSOLUTE)
set(CAVO_IOT_SDK_ROOT "${CAVO_IOT_SDK_ROOT}" CACHE PATH "iot-kit SDK source root")
get_filename_component(CAVO_MAKO_CORE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../mako-kit/mako-core" ABSOLUTE)
set(CAVO_MAKO_CORE_ROOT "${CAVO_MAKO_CORE_ROOT}" CACHE PATH "mako-core source root")
get_filename_component(CAVO_MAKER_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../maker-sdk" ABSOLUTE)
set(CAVO_MAKER_SDK_ROOT "${CAVO_MAKER_SDK_ROOT}" CACHE PATH "maker-sdk source root")
set(CAVO_MAKER_SDK_LIBRARY "${CAVO_MAKER_SDK_ROOT}/target/release/libmaker_sdk.dylib"
    CACHE FILEPATH "maker-sdk dynamic library used by local builds")

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network)
qt_standard_project_setup(REQUIRES 6.12)

set(CAVO_APP_SOURCES
    app/shell/main.cpp
    app/shell/app_controller.cpp
    app/shell/app_controller.h
    app/project/maker_sdk_port.h
    app/project/maker_sdk_adapter.cpp
    app/project/maker_sdk_adapter.h
    app/project/maker_sdk_worker.cpp
    app/project/maker_sdk_worker.h
    app/project/project_session.cpp
    app/project/project_session.h
    app/layout/layout_session.cpp
    app/layout/layout_session.h
    app/process/process_session.cpp
    app/process/process_session.h
    app/canvas/batch_canvas.cpp
    app/canvas/batch_canvas.h
    app/community/community_service.cpp
    app/community/community_service.h
    app/device/device_session.cpp
    app/device/device_session.h
    app/device/iot_app_worker.cpp
    app/device/iot_app_worker.h
    app/agent/agent_session.cpp
    app/agent/agent_session.h
    app/agent/mako_worker.cpp
    app/agent/mako_worker.h
)

qt_add_executable(cavo-studio ${CAVO_APP_SOURCES})

set_source_files_properties(app/shell/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(cavo-studio
    URI Cavo.Studio
    VERSION 1.0
    QML_FILES
        app/shell/qml/Main.qml
        app/shell/qml/ActionButton.qml
        app/shell/qml/StatusPill.qml
        app/shell/qml/Theme.qml
    RESOURCES
        app/shell/assets/cavo-mark.svg
)

target_include_directories(cavo-studio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/app/canvas
    ${CMAKE_CURRENT_SOURCE_DIR}/app/shell
    ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include
    ${CAVO_MAKER_SDK_ROOT}/include
)
target_compile_definitions(cavo-studio PRIVATE
    CAVO_DEFAULT_MAKER_SDK_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}"
)
target_link_libraries(cavo-studio PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
)

set_target_properties(cavo-studio PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Cavo Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.cavo.studio"
)

if(CAVO_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
