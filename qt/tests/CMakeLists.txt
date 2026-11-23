qt_add_executable(cavo-studio-combo-tests unit/studio_combo_tests.cpp)
target_compile_definitions(cavo-studio-combo-tests PRIVATE CAVO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(cavo-studio-combo-tests PRIVATE Qt6::QuickControls2 Qt6::Quick Qt6::Test)
add_test(NAME cavo-studio-combo-tests COMMAND cavo-studio-combo-tests)

qt_add_executable(cavo-theme-tests unit/theme_tests.cpp)
target_compile_definitions(cavo-theme-tests PRIVATE CAVO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(cavo-theme-tests PRIVATE Qt6::QuickControls2 Qt6::Quick Qt6::Test)
add_test(NAME cavo-theme-tests COMMAND cavo-theme-tests)

qt_add_executable(cavo-ink-tests
    unit/ink_drawing_tests.cpp
    ../app/canvas/ink_drawing.cpp
    ../app/canvas/ink_source.cpp
    ../app/canvas/ink_drawing.h
)
target_include_directories(cavo-ink-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(cavo-ink-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME cavo-ink-tests COMMAND cavo-ink-tests)
set_tests_properties(cavo-ink-tests PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-device-dispatch-tests
    unit/device_dispatch_tests.cpp
    ../app/device/device_session.cpp ../app/device/device_session.h
    ../app/device/iot_app_worker.cpp ../app/device/iot_app_worker.h)
target_include_directories(cavo-device-dispatch-tests PRIVATE
    ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include)
target_compile_definitions(cavo-device-dispatch-tests PRIVATE
    CAVO_IOT_APP_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}iot_app_ffi${CMAKE_SHARED_LIBRARY_SUFFIX}")
target_link_libraries(cavo-device-dispatch-tests PRIVATE Qt6::Core Qt6::Test)
add_test(NAME cavo-device-dispatch-tests COMMAND cavo-device-dispatch-tests)

qt_add_executable(cavo-unit-tests
    unit/session_tests.cpp
    ../app/shell/app_controller.cpp
    ../app/shell/app_controller_agent.cpp
    ../app/shell/app_controller_agent_domain.cpp
    ../app/shell/app_controller_agent_points.cpp
    ../app/shell/app_controller_agent_ink.cpp
    ../app/shell/app_controller_proposals.cpp
    ../app/shell/furniture_proposal.cpp
    ../app/shell/furniture_proposal.h
    ../app/shell/app_controller_examples.cpp
    ../app/shell/app_controller_projects.cpp
    ../app/shell/project_context.cpp
    ../app/shell/project_context.h
    ../app/shell/app_controller_context.cpp
    ../app/shell/app_controller_tabs.cpp
    ../app/shell/app_controller_workflows.cpp
    ../app/shell/app_controller_job.cpp
    ../app/shell/app_controller_router.cpp
    ../app/shell/app_controller_artwork.cpp
    ../app/shell/app_controller.h
    ../app/agent/agent_session.cpp
    ../app/agent/agent_execution.cpp
    ../app/agent/agent_diagnostics.cpp
    ../app/agent/agent_tool_manifest.cpp
    ../app/agent/agent_tool_manifest.h
    ../app/agent/agent_settings.cpp
    ../app/agent/agent_model_catalog.cpp
    ../app/agent/agent_settings.h
    ../app/agent/agent_images.cpp
    ../app/agent/agent_session.h
    ../app/project/project_session.cpp
    ../app/project/project_library.cpp
    ../app/project/project_library.h
    ../app/project/project_session.h
    ../app/project/maker_sdk_port.h
    ../app/project/maker_sdk_worker.cpp
    ../app/project/maker_sdk_worker.h
    ../app/project/maker_sdk_adapter.cpp
    ../app/project/maker_sdk_history.cpp
    ../app/project/maker_sdk_text.cpp
    ../app/project/maker_sdk_cover.cpp
    ../app/project/maker_sdk_scene3d.cpp
    ../app/project/geometry_asset.cpp
    ../app/project/engrave_preview.cpp
    ../app/project/maker_sdk_engrave.cpp
    ../app/project/maker_sdk_cam.cpp
    ../app/project/maker_sdk_router.cpp
    ../app/project/maker_sdk_ink.cpp
    ../app/project/maker_sdk_image.cpp
    ../app/project/project_session_image.cpp
    ../app/scene3d/scene3d_session.cpp
    ../app/scene3d/scene_furniture.cpp
    ../app/scene3d/scene_transform.cpp
    ../app/scene3d/scene_surface.cpp
    ../app/canvas/artwork_render.cpp
    ../app/canvas/ink_drawing.cpp
    ../app/canvas/ink_source.cpp
    ../app/canvas/ink_project_session.cpp
    ../app/canvas/ink_project_session.h
    ../app/scene3d/scene3d_engrave.cpp
    ../app/scene3d/scene3d_sampling.cpp
    ../app/project/maker_sdk_adapter.h
    ../app/layout/layout_session.cpp
    ../app/layout/layout_session.h
    ../app/process/process_session.cpp
    ../app/process/process_session.h
    ../app/canvas/batch_canvas.cpp
    ../app/canvas/batch_canvas.h
    ../app/canvas/inline_text_input.cpp
    ../app/canvas/inline_text_layout.cpp
    ../app/canvas/inline_text_input.h
    ../app/community/community_service.cpp
    ../app/community/community_covers.cpp
    ../app/community/example_projects.cpp
    ../app/community/community_service.h
    ../app/community/asset_service.cpp
    ../app/community/asset_service.h
    ../app/device/device_session.cpp
    ../app/device/device_session.h
    ../app/device/iot_app_worker.cpp
    ../app/device/iot_app_worker.h
    ../app/agent/mako_worker.cpp
    ../app/agent/mako_worker.h
)

qt_add_resources(cavo-unit-tests "artwork-test-data"
    PREFIX "/qt/qml/Cavo/Studio"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/.."
    FILES ../app/shell/assets/artwork/catalog.json
)

target_include_directories(cavo-unit-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include
    ${CAVO_MAKER_SDK_ROOT}/include
)
target_compile_definitions(cavo-unit-tests PRIVATE
    CAVO_TEST_MAKO_LIBRARY="${CAVO_MAKO_CORE_ROOT}/target/debug/libmako_core.dylib"
    CAVO_TEST_MAKER_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}"
    CAVO_TEST_MAKER_SDK_ROOT="${CAVO_MAKER_SDK_ROOT}"
    CAVO_DEFAULT_MAKER_SDK_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}"
    CAVO_DEFAULT_EXAMPLES_ROOT="${CAVO_DESKTOP_ROOT}/example/proj"
    CAVO_MAKER_SDK_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}maker_sdk${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CAVO_MAKO_CORE_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}mako_core${CMAKE_SHARED_LIBRARY_SUFFIX}"
    CAVO_IOT_APP_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}iot_app_ffi${CMAKE_SHARED_LIBRARY_SUFFIX}"
)
target_link_libraries(cavo-unit-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test Qt6::Sql)
cavo_add_runtime_configuration(cavo-unit-tests)
add_test(NAME cavo-unit-tests COMMAND cavo-unit-tests)
set_tests_properties(cavo-unit-tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software")

# Exercise independent real SDK sessions without sharing the mutable legacy test file.
get_target_property(cavo_tabs_sources cavo-unit-tests SOURCES)
list(FILTER cavo_tabs_sources INCLUDE REGEX "^\\.\\./app/")
qt_add_executable(cavo-project-tabs-tests unit/project_tabs_tests.cpp ${cavo_tabs_sources})
target_include_directories(cavo-project-tabs-tests PRIVATE
    ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include ${CAVO_MAKER_SDK_ROOT}/include)
get_target_property(cavo_tabs_definitions cavo-unit-tests COMPILE_DEFINITIONS)
target_compile_definitions(cavo-project-tabs-tests PRIVATE ${cavo_tabs_definitions}
    CAVO_IMAGE_FIXTURE="$<TARGET_FILE:cavo-mako-image-fixture>")
target_link_libraries(cavo-project-tabs-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test Qt6::Sql)
cavo_add_runtime_configuration(cavo-project-tabs-tests)
add_dependencies(cavo-project-tabs-tests cavo-mako-image-fixture)
add_test(NAME cavo-project-tabs-tests COMMAND cavo-project-tabs-tests)
set_tests_properties(cavo-project-tabs-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-community-import-tests unit/community_import_tests.cpp ${cavo_tabs_sources})
target_include_directories(cavo-community-import-tests PRIVATE
    ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-community-import-tests PRIVATE ${cavo_tabs_definitions})
target_link_libraries(cavo-community-import-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test Qt6::Sql)
cavo_add_runtime_configuration(cavo-community-import-tests)
add_test(NAME cavo-community-import-tests COMMAND cavo-community-import-tests)
set_tests_properties(cavo-community-import-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-agent-project-tests unit/agent_project_tests.cpp ${cavo_tabs_sources})
target_include_directories(cavo-agent-project-tests PRIVATE
    ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-agent-project-tests PRIVATE ${cavo_tabs_definitions}
    CAVO_REAL_MAKO_LIBRARY="${CAVO_MAKO_CORE_LIBRARY}")
target_link_libraries(cavo-agent-project-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test Qt6::Sql)
cavo_add_runtime_configuration(cavo-agent-project-tests)
add_test(NAME cavo-agent-project-tests COMMAND cavo-agent-project-tests)
set_tests_properties(cavo-agent-project-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-agent-scenario-tests unit/agent_scenario_tests.cpp ${cavo_tabs_sources})
target_include_directories(cavo-agent-scenario-tests PRIVATE
    ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include
    ${CAVO_MAKO_CORE_ROOT}/include ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-agent-scenario-tests PRIVATE ${cavo_tabs_definitions}
    CAVO_REAL_MAKO_LIBRARY="${CAVO_MAKO_CORE_LIBRARY}")
target_link_libraries(cavo-agent-scenario-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test Qt6::Sql)
cavo_add_runtime_configuration(cavo-agent-scenario-tests)
add_test(NAME cavo-agent-scenario-tests COMMAND cavo-agent-scenario-tests)
set_tests_properties(cavo-agent-scenario-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-scene3d-tests
    unit/scene3d_tests.cpp
    ../app/scene3d/scene_camera.cpp
    ../app/scene3d/scene_picking.cpp
    ../app/scene3d/scene_geometry.cpp
    ../app/scene3d/scene3d_session.cpp
    ../app/scene3d/scene_furniture.cpp
    ../app/scene3d/scene_transform.cpp
    ../app/scene3d/scene_surface.cpp
    ../app/canvas/artwork_render.cpp
    ../app/scene3d/scene3d_engrave.cpp
    ../app/scene3d/scene3d_sampling.cpp
    ../app/project/project_session.cpp
    ../app/project/maker_sdk_worker.cpp
    ../app/project/maker_sdk_adapter.cpp
    ../app/project/maker_sdk_history.cpp
    ../app/project/maker_sdk_text.cpp
    ../app/project/maker_sdk_cover.cpp
    ../app/project/maker_sdk_scene3d.cpp
    ../app/project/geometry_asset.cpp
    ../app/project/engrave_preview.cpp
    ../app/project/maker_sdk_engrave.cpp
    ../app/project/maker_sdk_cam.cpp
    ../app/project/maker_sdk_router.cpp
    ../app/project/maker_sdk_ink.cpp
    ../app/project/maker_sdk_image.cpp
    ../app/project/project_session_image.cpp
)
target_include_directories(cavo-scene3d-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-scene3d-tests PRIVATE CAVO_TEST_MAKER_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}" CAVO_TEST_EXAMPLES_ROOT="${CAVO_DESKTOP_ROOT}/example/proj" CAVO_TEST_MAKER_SDK_ROOT="${CAVO_MAKER_SDK_ROOT}")
target_link_libraries(cavo-scene3d-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
if(CAVO_FILAMENT_ROOT)
    target_sources(cavo-scene3d-tests PRIVATE unit/surface_render_probe.mm)
    set_source_files_properties(unit/surface_render_probe.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_compile_definitions(cavo-scene3d-tests PRIVATE CAVO_TEST_METAL_SURFACE=1)
    target_link_libraries(cavo-scene3d-tests PRIVATE Qt6::Quick)
    cavo_link_filament(cavo-scene3d-tests)
endif()
add_test(NAME cavo-scene3d-tests COMMAND cavo-scene3d-tests)

get_target_property(cavo_ink_project_sources cavo-scene3d-tests SOURCES)
list(FILTER cavo_ink_project_sources INCLUDE REGEX "^\\.\\./app/project/")
qt_add_executable(cavo-ink-project-tests
    unit/ink_project_tests.cpp
    ../app/canvas/ink_drawing.cpp
    ../app/canvas/ink_source.cpp
    ../app/canvas/ink_project_session.cpp
    ../app/canvas/ink_project_session.h
    ${cavo_ink_project_sources}
)
target_include_directories(cavo-ink-project-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-ink-project-tests PRIVATE CAVO_TEST_MAKER_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}")
target_link_libraries(cavo-ink-project-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME cavo-ink-project-tests COMMAND cavo-ink-project-tests)
set_tests_properties(cavo-ink-project-tests PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

qt_add_executable(cavo-image-trace-tests unit/image_trace_tests.cpp ../app/canvas/artwork_render.cpp ${cavo_ink_project_sources})
target_include_directories(cavo-image-trace-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_MAKER_SDK_ROOT}/include)
target_compile_definitions(cavo-image-trace-tests PRIVATE CAVO_TEST_MAKER_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}")
target_link_libraries(cavo-image-trace-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
add_test(NAME cavo-image-trace-tests COMMAND cavo-image-trace-tests)

qt_add_executable(cavo-community-tests
    unit/community_tests.cpp
    ../app/community/community_service.cpp
    ../app/community/community_covers.cpp
    ../app/community/example_projects.cpp
    ../app/community/asset_service.cpp
)
target_include_directories(cavo-community-tests PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(cavo-community-tests PRIVATE CAVO_DEFAULT_EXAMPLES_ROOT="${CAVO_DESKTOP_ROOT}/example/proj")
target_link_libraries(cavo-community-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
add_test(NAME cavo-community-tests COMMAND cavo-community-tests)

qt_add_executable(cavo-runtime-configuration-tests unit/runtime_configuration_tests.cpp)
target_include_directories(cavo-runtime-configuration-tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(cavo-runtime-configuration-tests PRIVATE Qt6::Core Qt6::Test)
cavo_add_runtime_configuration(cavo-runtime-configuration-tests)
add_test(NAME cavo-runtime-configuration-tests COMMAND cavo-runtime-configuration-tests)

foreach(fixture IN ITEMS cavo-mako-image-fixture cavo-mako-legacy-fixture cavo-mako-old-credential-fixture)
    add_library(${fixture} SHARED fixtures/mako_image_fixture.cpp)
    target_include_directories(${fixture} PRIVATE ${CAVO_MAKO_CORE_ROOT}/include)
    target_link_libraries(${fixture} PRIVATE Qt6::Core)
endforeach()
target_compile_definitions(cavo-mako-legacy-fixture PRIVATE CAVO_FIXTURE_NO_IMAGE)
target_compile_definitions(cavo-mako-old-credential-fixture PRIVATE CAVO_FIXTURE_NO_EXPLICIT)
qt_add_executable(cavo-agent-settings-tests
    unit/agent_settings_tests.cpp
    ../app/agent/agent_settings.cpp
    ../app/agent/agent_model_catalog.cpp
    ../app/agent/agent_session.cpp
    ../app/agent/agent_execution.cpp
    ../app/agent/agent_diagnostics.cpp
    ../app/agent/agent_tool_manifest.cpp
    ../app/agent/agent_images.cpp
    ../app/agent/mako_worker.cpp
)
target_include_directories(cavo-agent-settings-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_MAKO_CORE_ROOT}/include)
target_compile_definitions(cavo-agent-settings-tests PRIVATE
    CAVO_IMAGE_FIXTURE="$<TARGET_FILE:cavo-mako-image-fixture>"
    CAVO_OLD_CREDENTIAL_FIXTURE="$<TARGET_FILE:cavo-mako-old-credential-fixture>"
    CAVO_REAL_MAKO_LIBRARY="${CAVO_MAKO_CORE_LIBRARY}"
    CAVO_MAKO_CORE_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}mako_core${CMAKE_SHARED_LIBRARY_SUFFIX}"
)
target_link_libraries(cavo-agent-settings-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
add_dependencies(cavo-agent-settings-tests cavo-mako-image-fixture cavo-mako-old-credential-fixture)
add_test(NAME cavo-agent-settings-tests COMMAND cavo-agent-settings-tests)
qt_add_executable(cavo-agent-image-tests
    unit/agent_image_tests.cpp
    ../app/agent/agent_settings.cpp
    ../app/agent/agent_model_catalog.cpp
    ../app/agent/agent_session.cpp
    ../app/agent/agent_execution.cpp
    ../app/agent/agent_diagnostics.cpp
    ../app/agent/agent_tool_manifest.cpp
    ../app/agent/agent_images.cpp
    ../app/agent/mako_worker.cpp
)
target_include_directories(cavo-agent-image-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_MAKO_CORE_ROOT}/include)
target_compile_definitions(cavo-agent-image-tests PRIVATE
    CAVO_IMAGE_FIXTURE="$<TARGET_FILE:cavo-mako-image-fixture>"
    CAVO_LEGACY_FIXTURE="$<TARGET_FILE:cavo-mako-legacy-fixture>"
    CAVO_MAKO_CORE_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}mako_core${CMAKE_SHARED_LIBRARY_SUFFIX}"
)
target_link_libraries(cavo-agent-image-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
add_dependencies(cavo-agent-image-tests cavo-mako-image-fixture cavo-mako-legacy-fixture)
add_test(NAME cavo-agent-image-tests COMMAND cavo-agent-image-tests)
set_tests_properties(cavo-agent-image-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

add_test(
    NAME cavo-prototype-contract
    COMMAND ${CMAKE_COMMAND}
        -DPROJECT_ROOT=${CMAKE_SOURCE_DIR}
        -DDESKTOP_ROOT=${CAVO_DESKTOP_ROOT}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/prototype_contract.cmake
)

qt_add_executable(cavo-chat-markdown-tests
    unit/chat_markdown_tests.cpp
    ../app/shell/chat_markdown.cpp
    ../app/shell/chat_markdown.h
)
target_include_directories(cavo-chat-markdown-tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(cavo-chat-markdown-tests PRIVATE Qt6::Gui Qt6::Quick Qt6::Test)
add_test(NAME cavo-chat-markdown-tests COMMAND cavo-chat-markdown-tests)
set_tests_properties(cavo-chat-markdown-tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software;QT_QUICK_BACKEND=software")

foreach(account_host IN ITEMS cavo-unit-tests cavo-project-tabs-tests cavo-community-import-tests cavo-agent-project-tests cavo-agent-scenario-tests)
    target_link_libraries(${account_host} PRIVATE cavo-account-access)
endforeach()

qt_add_executable(cavo-device-access-tests
    unit/device_access_tests.cpp
    ../app/device/device_session.cpp ../app/device/device_session.h
    ../app/device/iot_app_worker.cpp ../app/device/iot_app_worker.h
    ../app/community/asset_service.cpp ../app/community/asset_service.h)
target_include_directories(cavo-device-access-tests PRIVATE ${CMAKE_SOURCE_DIR} ${CAVO_IOT_SDK_ROOT}/app-ffi/include)
target_compile_definitions(cavo-device-access-tests PRIVATE CAVO_IOT_APP_LIBRARY_NAME="${CMAKE_SHARED_LIBRARY_PREFIX}iot_app_ffi${CMAKE_SHARED_LIBRARY_SUFFIX}")
target_link_libraries(cavo-device-access-tests PRIVATE cavo-account-access Qt6::Test)
add_test(NAME cavo-device-access-tests COMMAND cavo-device-access-tests)
