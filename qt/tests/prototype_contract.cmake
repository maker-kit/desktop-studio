if(NOT DEFINED PROJECT_ROOT)
    message(FATAL_ERROR "PROJECT_ROOT is required")
endif()

if(NOT DEFINED DESKTOP_ROOT)
    get_filename_component(DESKTOP_ROOT "${PROJECT_ROOT}/.." ABSOLUTE)
endif()
set(PROTOTYPE_FILE "${DESKTOP_ROOT}/docs/design/ui/prototype-v2.html")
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

assert_contains("${MAIN_QML}" "height: 44" "Qt 44px top bar")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: 64" "Qt primary rail width")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: 244" "Qt secondary panel width")
assert_contains("${MAIN_QML}" "Layout.preferredWidth: 236" "Qt inspector width")

# The approved 2026-11-13 viewport correction supersedes the outer canvas padding.
assert_contains("${PROTOTYPE}" ".cv-ruler-top{left:20px;right:0;top:0;" "prototype ruler at viewport top")
assert_contains("${PROTOTYPE}" ".cv-ruler-left{left:0;top:20px;bottom:0;" "prototype ruler at viewport left")
assert_contains("${MAIN_QML}" "objectName: \"workspaceHorizontalRuler\"" "Qt horizontal viewport ruler")
assert_contains("${MAIN_QML}" "objectName: \"workspaceVerticalRuler\"" "Qt vertical viewport ruler")
assert_contains("${MAIN_QML}" "objectName: \"canvasToolsOverlay\"" "Qt floating canvas tools")
assert_contains("${MAIN_QML}" "anchors.fill: canvas" "Qt tools overlay follows the inner canvas")
assert_contains("${MAIN_QML}" "anchors.horizontalCenter: parent.horizontalCenter" "Qt floating controls centered")

assert_contains("${THEME_QML}" "dark ? \"#17191E\" : \"#F1F3F6\"" "Qt background token")
assert_contains("${THEME_QML}" "dark ? \"#23262D\" : \"#FFFFFF\"" "Qt surface token")
assert_contains("${THEME_QML}" "dark ? \"#EDF1F8\" : \"#202733\"" "Qt text token")
assert_contains("${THEME_QML}" "dark ? \"#A0AABA\" : \"#687283\"" "Qt muted text token")
assert_contains("${THEME_QML}" "dark ? \"#383D47\" : \"#E5E9EF\"" "Qt border token")
assert_contains("${PROTOTYPE}" "aria-label=\"hi cavor\"" "V2 brand greeting")
assert_contains("${MAIN_QML}" "value: app.themeName" "shared theme binding")
assert_contains("${THEME_QML}" "\"laser\", \"gradient\", \"lavender\", \"tiffany\", \"orange\", \"apricot\", \"yellow\", \"cabernet\", \"glacier\", \"blue\", \"teal\", \"green\", \"coral\"" "thirteen themes in approved order")
