cmake_minimum_required(VERSION 3.24)

project(CavoStudio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(CAVO_BUILD_TESTS "Build Cavo Studio tests" ON)
get_filename_component(CAVO_DESKTOP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(CAVO_IOT_SDK_ROOT "${CAVO_DESKTOP_ROOT}/../../iot-kit/sdk" ABSOLUTE)
set(CAVO_IOT_SDK_ROOT "${CAVO_IOT_SDK_ROOT}" CACHE PATH "iot-kit SDK source root")
get_filename_component(CAVO_MAKO_CORE_ROOT "${CAVO_DESKTOP_ROOT}/../../mako-kit/mako-core" ABSOLUTE)
set(CAVO_MAKO_CORE_ROOT "${CAVO_MAKO_CORE_ROOT}" CACHE PATH "mako-core source root")
get_filename_component(CAVO_MAKER_SDK_ROOT "${CAVO_DESKTOP_ROOT}/../maker-sdk" ABSOLUTE)
set(CAVO_MAKER_SDK_ROOT "${CAVO_MAKER_SDK_ROOT}" CACHE PATH "maker-sdk source root")
set(CAVO_MAKER_SDK_LIBRARY "${CAVO_MAKER_SDK_ROOT}/target/release/libmaker_sdk.dylib"
    CACHE FILEPATH "maker-sdk dynamic library used by local builds")
set(CAVO_IOT_APP_LIBRARY "${CAVO_IOT_SDK_ROOT}/target/release/${CMAKE_SHARED_LIBRARY_PREFIX}iot_app_ffi${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CACHE FILEPATH "iot-app-ffi dynamic library bundled by install")
set(CAVO_MAKO_CORE_LIBRARY "${CAVO_MAKO_CORE_ROOT}/target/release/${CMAKE_SHARED_LIBRARY_PREFIX}mako_core${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CACHE FILEPATH "mako-core dynamic library bundled by install")

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network Sql)
qt_standard_project_setup(REQUIRES 6.12)
include(cmake/filament.cmake)

function(cavo_file_sha256 path output)
    if(EXISTS "${path}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
        file(SHA256 "${path}" digest)
        set(${output} "${digest}" PARENT_SCOPE)
    else()
        set(${output} "not-built" PARENT_SCOPE)
    endif()
endfunction()

function(cavo_git_revision root output)
    execute_process(
        COMMAND git -C "${root}" rev-parse HEAD
        OUTPUT_VARIABLE revision
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT revision)
        set(revision "unknown")
    endif()
    set(${output} "${revision}" PARENT_SCOPE)
endfunction()

cavo_file_sha256("${CAVO_MAKER_SDK_LIBRARY}" CAVO_MAKER_SDK_SHA256)
cavo_file_sha256("${CAVO_IOT_APP_LIBRARY}" CAVO_IOT_APP_SHA256)
cavo_file_sha256("${CAVO_MAKO_CORE_LIBRARY}" CAVO_MAKO_CORE_SHA256)
cavo_git_revision("${CAVO_MAKER_SDK_ROOT}" CAVO_MAKER_SDK_REVISION)
cavo_git_revision("${CAVO_IOT_SDK_ROOT}" CAVO_IOT_SDK_REVISION)
cavo_git_revision("${CAVO_MAKO_CORE_ROOT}" CAVO_MAKO_CORE_REVISION)
if(NOT QT6_INSTALL_PREFIX)
    set(QT6_INSTALL_PREFIX "${CMAKE_PREFIX_PATH}")
endif()
configure_file(cmake/runtime-manifest.txt.in runtime-manifest.txt @ONLY)

set(CAVO_RUNTIME_CONFIG_FILE "${CMAKE_CURRENT_SOURCE_DIR}/config/unconfigured.json"
    CACHE FILEPATH "Non-secret runtime configuration bundled with this build")
if(NOT EXISTS "${CAVO_RUNTIME_CONFIG_FILE}")
    message(FATAL_ERROR "CAVO_RUNTIME_CONFIG_FILE does not exist")
endif()
function(cavo_add_runtime_configuration target)
    set_source_files_properties("${CAVO_RUNTIME_CONFIG_FILE}" PROPERTIES QT_RESOURCE_ALIAS runtime.json)
    qt_add_resources(${target} "${target}-runtime-configuration"
        PREFIX "/cavo" FILES "${CAVO_RUNTIME_CONFIG_FILE}")
endfunction()

set(CAVO_APP_SOURCES
    app/shell/main.cpp
    app/shell/chat_markdown.cpp
    app/shell/chat_markdown.h
    app/shell/app_controller.cpp
    app/shell/app_controller_agent.cpp
    app/shell/app_controller_agent_domain.cpp
    app/shell/app_controller_agent_points.cpp
    app/shell/app_controller_agent_ink.cpp
    app/shell/app_controller_proposals.cpp
    app/shell/furniture_proposal.cpp
    app/shell/furniture_proposal.h
    app/shell/app_controller_examples.cpp
    app/shell/app_controller_projects.cpp
    app/shell/project_context.cpp
    app/shell/project_context.h
    app/shell/app_controller_context.cpp
    app/shell/app_controller_tabs.cpp
    app/shell/app_controller_workflows.cpp
    app/shell/app_controller_job.cpp
    app/shell/app_controller_router.cpp
    app/shell/app_controller_artwork.cpp
    app/shell/app_controller.h
    app/shell/runtime_configuration.h
    app/project/maker_sdk_port.h
    app/project/maker_sdk_adapter.cpp
    app/project/maker_sdk_history.cpp
    app/project/maker_sdk_text.cpp
    app/project/maker_sdk_cover.cpp
    app/project/maker_sdk_scene3d.cpp
    app/project/geometry_asset.cpp
    app/project/engrave_preview.cpp
    app/project/maker_sdk_engrave.cpp
    app/project/maker_sdk_cam.cpp
    app/project/maker_sdk_router.cpp
    app/project/maker_sdk_ink.cpp
    app/project/maker_sdk_image.cpp
    app/project/project_session_image.cpp
    app/scene3d/scene3d_session.cpp
    app/scene3d/scene_furniture.cpp
    app/scene3d/scene_transform.cpp
    app/scene3d/scene_surface.cpp
    app/canvas/artwork_render.cpp
    app/scene3d/scene3d_engrave.cpp
    app/scene3d/scene3d_sampling.cpp
    app/scene3d/scene_camera.cpp
    app/scene3d/scene_viewport.cpp
    app/scene3d/scene_viewport.h
    app/scene3d/scene_picking.cpp
    app/scene3d/scene_geometry.cpp
    app/project/maker_sdk_adapter.h
    app/project/maker_sdk_worker.cpp
    app/project/maker_sdk_worker.h
    app/project/project_session.cpp
    app/project/project_library.cpp
    app/project/project_library.h
    app/project/project_session.h
    app/layout/layout_session.cpp
    app/layout/layout_session.h
    app/process/process_session.cpp
    app/process/process_session.h
    app/canvas/batch_canvas.cpp
    app/canvas/batch_canvas.h
    app/canvas/ink_drawing.cpp
    app/canvas/ink_source.cpp
    app/canvas/ink_project_session.cpp
    app/canvas/ink_project_session.h
    app/canvas/ink_drawing.h
    app/canvas/inline_text_input.cpp
    app/canvas/inline_text_layout.cpp
    app/canvas/inline_text_input.h
    app/community/community_service.cpp
    app/community/community_covers.cpp
    app/community/example_projects.cpp
    app/community/community_service.h
    app/community/asset_service.cpp
    app/community/asset_service.h
    app/device/device_session.cpp
    app/device/device_session.h
    app/device/iot_app_worker.cpp
    app/device/iot_app_worker.h
    app/agent/agent_session.cpp
    app/agent/agent_execution.cpp
    app/agent/agent_diagnostics.cpp
    app/agent/agent_tool_manifest.cpp
    app/agent/agent_tool_manifest.h
    app/agent/agent_settings.cpp
    app/agent/agent_model_catalog.cpp
    app/agent/agent_settings.h
    app/agent/agent_images.cpp
    app/agent/agent_session.h
    app/agent/mako_worker.cpp
    app/agent/mako_worker.h
)

add_library(cavo-account-access STATIC
    app/account/device_access.cpp app/account/device_access.h
    app/account/device_access_session.cpp
    app/account/credential_store.cpp app/account/credential_store.h)
target_include_directories(cavo-account-access PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cavo-account-access PUBLIC Qt6::Core Qt6::Network)
if(APPLE)
    target_link_libraries(cavo-account-access PRIVATE "-framework Security")
endif()

qt_add_executable(cavo-studio ${CAVO_APP_SOURCES})
set_property(TARGET cavo-studio APPEND PROPERTY LINK_DEPENDS
    "${CAVO_MAKER_SDK_LIBRARY}" "${CAVO_IOT_APP_LIBRARY}" "${CAVO_MAKO_CORE_LIBRARY}")
target_link_libraries(cavo-studio PRIVATE cavo-account-access)
cavo_link_filament(cavo-studio)

set_source_files_properties(app/shell/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(cavo-studio
    URI Cavo.Studio
    VERSION 1.0
    QML_FILES
        app/shell/qml/Main.qml
        app/shell/qml/ProjectTabs.qml
        app/shell/qml/AgentSettingsDialog.qml
        app/shell/qml/AccountDeviceDialog.qml
        app/shell/qml/ChatMessage.qml
        app/shell/qml/ChatTurnActivity.qml
        app/shell/qml/BrandActivity.qml
        app/shell/qml/FurnitureProposalCard.qml
        app/shell/qml/AssistantDivider.qml
        app/shell/qml/AssistantPanel.qml
        app/shell/qml/HomePage.qml
        app/shell/qml/RecentProjectCard.qml
        app/shell/qml/ProjectCoverRenderer.qml
        app/shell/qml/NewProjectDialog.qml
        app/shell/qml/ModelImportOptions.qml
        app/shell/qml/CanvasToolbar.qml
        app/shell/qml/ArtworkPicker.qml
        app/shell/qml/ExampleCard.qml
        app/shell/qml/WorkCover.qml
        app/shell/qml/InlineTextEditor.qml
        app/shell/qml/ObjectInspector.qml
        app/shell/qml/ImageTraceEditor.qml
        app/shell/qml/ProcessInspector.qml
        app/shell/qml/JobProgressCard.qml
        app/shell/qml/JobExecutionActions.qml
        app/shell/qml/SceneInspector.qml
        app/shell/qml/FurnitureInspector.qml
        app/shell/qml/BoxPanelInspector.qml
        app/shell/qml/ChatMessageActions.qml
        app/shell/qml/SceneProcessInspector.qml
        app/shell/qml/ActionButton.qml
        app/shell/qml/StudioIcon.qml
        app/shell/qml/StudioComboBox.qml
        app/shell/qml/StudioField.qml
        app/shell/qml/StudioScrollView.qml
        app/shell/qml/RailButton.qml
        app/shell/qml/CanvasRuler.qml
        app/shell/qml/StatusPill.qml
        app/shell/qml/Theme.qml
    RESOURCES
        app/shell/assets/artwork/catalog.json
        app/shell/assets/cavo-mark.svg
        app/shell/assets/icons/arrow-left.svg
        app/shell/assets/icons/arrow-right.svg
        app/shell/assets/icons/arrow-up.svg
        app/shell/assets/icons/arrow-up-right.svg
        app/shell/assets/icons/camera.svg
        app/shell/assets/icons/copy.svg
        app/shell/assets/icons/reply.svg
        app/shell/assets/icons/check.svg
        app/shell/assets/icons/cloud.svg
        app/shell/assets/icons/loader-circle.svg
        app/shell/assets/icons/refresh-cw.svg
        app/shell/assets/icons/info.svg
        app/shell/assets/icons/box.svg
        app/shell/assets/icons/ellipsis-vertical.svg
        app/shell/assets/icons/ellipsis.svg
        app/shell/assets/icons/lock-keyhole.svg
        app/shell/assets/icons/align-center-horizontal.svg
        app/shell/assets/icons/chevron-down.svg
        app/shell/assets/icons/chevron-right.svg
        app/shell/assets/icons/eye.svg
        app/shell/assets/icons/file-pen-line.svg
        app/shell/assets/icons/folder-open.svg
        app/shell/assets/icons/house.svg
        app/shell/assets/icons/image.svg
        app/shell/assets/icons/image-plus.svg
        app/shell/assets/icons/layers-2.svg
        app/shell/assets/icons/moon.svg
        app/shell/assets/icons/orbit.svg
        app/shell/assets/icons/move-3d.svg
        app/shell/assets/icons/mouse-pointer-2.svg
        app/shell/assets/icons/plus.svg
        app/shell/assets/icons/printer.svg
        app/shell/assets/icons/route.svg
        app/shell/assets/icons/scan-line.svg
        app/shell/assets/icons/redo-2.svg
        app/shell/assets/icons/settings-2.svg
        app/shell/assets/icons/shapes.svg
        app/shell/assets/icons/sparkles.svg
        app/shell/assets/icons/sun.svg
        app/shell/assets/icons/type.svg
        app/shell/assets/icons/trees.svg
        app/shell/assets/icons/undo-2.svg
        app/shell/assets/icons/user-round.svg
        app/shell/assets/icons/x.svg
        app/shell/assets/icons/LICENSE.lucide
)

target_include_directories(cavo-studio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/app/canvas
    ${CMAKE_CURRENT_SOURCE_DIR}/app/scene3d
    ${CMAKE_CURRENT_SOURCE_DIR}/app/shell
    ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include
    ${CAVO_MAKER_SDK_ROOT}/include
)
target_compile_definitions(cavo-studio PRIVATE
    CAVO_DEFAULT_MAKER_SDK_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}"
    CAVO_DEFAULT_EXAMPLES_ROOT="${CAVO_DESKTOP_ROOT}/example/proj"
    CAVO_MAKER_SDK_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}maker_sdk${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CAVO_IOT_APP_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}iot_app_ffi${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CAVO_MAKO_CORE_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}mako_core${CMAKE_SHARED_LIBRARY_SUFFIX}"
)
target_link_libraries(cavo-studio PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
    Qt6::Sql
)
cavo_add_runtime_configuration(cavo-studio)

set_target_properties(cavo-studio PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Cavo Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.cavo.studio"
)

install(TARGETS cavo-studio
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)

if(APPLE)
    add_custom_command(TARGET cavo-studio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:cavo-studio>/Contents/Frameworks"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CAVO_MAKER_SDK_LIBRARY}" "${CAVO_IOT_APP_LIBRARY}" "${CAVO_MAKO_CORE_LIBRARY}"
            "$<TARGET_BUNDLE_DIR:cavo-studio>/Contents/Frameworks"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CAVO_DESKTOP_ROOT}/example/proj"
            "$<TARGET_BUNDLE_DIR:cavo-studio>/Contents/Resources/example/proj"
        VERBATIM)
    set(CAVO_BUNDLE_FRAMEWORKS "cavo-studio.app/Contents/Frameworks")
    set(CAVO_BUNDLE_RESOURCES "cavo-studio.app/Contents/Resources")
    install(DIRECTORY "${CAVO_DESKTOP_ROOT}/example/proj" DESTINATION "${CAVO_BUNDLE_RESOURCES}/example")
    install(FILES
        "${CAVO_MAKER_SDK_LIBRARY}"
        "${CAVO_IOT_APP_LIBRARY}"
        "${CAVO_MAKO_CORE_LIBRARY}"
        DESTINATION "${CAVO_BUNDLE_FRAMEWORKS}"
        OPTIONAL
    )
    install(FILES "${CAVO_DESKTOP_ROOT}/LICENSE" README.md THIRD_PARTY_NOTICES.md
        "${CMAKE_CURRENT_BINARY_DIR}/runtime-manifest.txt"
        DESTINATION "${CAVO_BUNDLE_RESOURCES}/licenses"
    )
    install(FILES app/shell/assets/icons/LICENSE.lucide
        DESTINATION "${CAVO_BUNDLE_RESOURCES}/licenses"
    )
    if(CAVO_FILAMENT_ROOT)
        install(FILES app/scene3d/filament-notices.txt app/scene3d/filament-provenance.json
            DESTINATION "${CAVO_BUNDLE_RESOURCES}/licenses")
    endif()
    find_program(CAVO_MACDEPLOYQT macdeployqt HINTS "${QT6_INSTALL_PREFIX}/bin" "/opt/homebrew/opt/qt/bin")
    if(NOT CAVO_MACDEPLOYQT)
        message(FATAL_ERROR "macdeployqt is required to create the Cavo Studio bundle")
    endif()
    configure_file(cmake/deploy-macos.cmake.in deploy-macos.cmake @ONLY)
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/deploy-macos.cmake")
else()
    qt_generate_deploy_qml_app_script(
        TARGET cavo-studio
        OUTPUT_SCRIPT cavo_deploy_script
        NO_TRANSLATIONS
        NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${cavo_deploy_script})
endif()

if(CAVO_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
