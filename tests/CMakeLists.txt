qt_add_executable(cavo-unit-tests
    unit/session_tests.cpp
    ../app/project/project_session.cpp
    ../app/project/project_session.h
    ../app/project/maker_sdk_port.h
    ../app/project/maker_sdk_worker.cpp
    ../app/project/maker_sdk_worker.h
    ../app/project/maker_sdk_adapter.cpp
    ../app/project/maker_sdk_adapter.h
    ../app/layout/layout_session.cpp
    ../app/layout/layout_session.h
    ../app/process/process_session.cpp
    ../app/process/process_session.h
    ../app/canvas/batch_canvas.cpp
    ../app/canvas/batch_canvas.h
    ../app/community/community_service.cpp
    ../app/community/community_service.h
    ../app/agent/mako_worker.cpp
    ../app/agent/mako_worker.h
)

target_include_directories(cavo-unit-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CAVO_MAKO_CORE_ROOT}/include
    ${CAVO_MAKER_SDK_ROOT}/include
)
target_compile_definitions(cavo-unit-tests PRIVATE
    CAVO_TEST_MAKO_LIBRARY="${CAVO_MAKO_CORE_ROOT}/target/debug/libmako_core.dylib"
    CAVO_TEST_MAKER_LIBRARY="${CAVO_MAKER_SDK_LIBRARY}"
)
target_link_libraries(cavo-unit-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Test)
add_test(NAME cavo-unit-tests COMMAND cavo-unit-tests)
set_tests_properties(cavo-unit-tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QSG_RHI_BACKEND=software")
