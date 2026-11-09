if(NOT DEFINED PROJECT_ROOT)
    message(FATAL_ERROR "PROJECT_ROOT is required")
endif()

set(PROTOTYPE_FILE "${PROJECT_ROOT}/docs/design/ui/prototype.html")
set(MAIN_QML_FILE "${PROJECT_ROOT}/app/shell/qml/Main.qml")
set(THEME_QML_FILE "${PROJECT_ROOT}/app/shell/qml/Theme.qml")

foreach(FILE_PATH IN ITEMS "${PROTOTYPE_FILE}" "${MAIN_QML_FILE}" "${THEME_QML_FILE}")
    if(NOT EXISTS "${FILE_PATH}")
        message(FATAL_ERROR "Prototype contract input is missing: ${FILE_PATH}")
    endif()
endforeach()

file(READ "${PROTOTYPE_FILE}" PROTOTYPE)
file(READ "${MAIN_QML_FILE}" MAIN_QML)
file(READ "${THEME_QML_FILE}" THEME_QML)

function(assert_contains CONTENT NEEDLE LABEL)
    string(FIND "${CONTENT}" "${NEEDLE}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "Prototype contract drift: ${LABEL}")
    endif()
endfunction()

# These are the approved v3.1 shell constants shared by the HTML baseline and Qt.
assert_contains("${PROTOTYPE}" "grid-template-columns:64px 244px minmax(0,1fr) 236px" "prototype workspace columns")
assert_contains("${PROTOTYPE}" ".cv-head{height:44px;min-height:44px" "prototype 44px top bar")
assert_contains("${PROTOTYPE}" ".cv-canvas{padding:14px 13px 12px}" "prototype canvas padding")

assert_contains("${MAIN_QML}" "height: 44" "Qt 44px top bar")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: 64" "Qt primary rail width")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: visible ? 244 : 0" "Qt secondary panel width")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: 236" "Qt inspector width")
assert_contains("${MAIN_QML}" "anchors.leftMargin: 13" "Qt canvas left padding")
assert_contains("${MAIN_QML}" "anchors.rightMargin: 13" "Qt canvas right padding")
assert_contains("${MAIN_QML}" "anchors.topMargin: 14" "Qt canvas top padding")
assert_contains("${MAIN_QML}" "anchors.bottomMargin: 12" "Qt canvas bottom padding")

assert_contains("${THEME_QML}" "dark ? \"#17191E\" : \"#F1F3F6\"" "Qt background token")
assert_contains("${THEME_QML}" "dark ? \"#23262D\" : \"#FFFFFF\"" "Qt surface token")
assert_contains("${THEME_QML}" "dark ? \"#EDF1F8\" : \"#202733\"" "Qt text token")
assert_contains("${THEME_QML}" "dark ? \"#A0AABA\" : \"#687283\"" "Qt muted text token")
assert_contains("${THEME_QML}" "dark ? \"#383D47\" : \"#E5E9EF\"" "Qt border token")
