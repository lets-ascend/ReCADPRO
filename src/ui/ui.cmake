# Included from the top-level CMakeLists.txt when FAB_BUILD_APP=ON.
# Builds the QML module library `fab_ui` (with plugin `fab_uiplugin`) and the
# `fabcad` executable, linking only Qt6::Core, Qt6::Gui, Qt6::Qml, Qt6::Quick.

qt_add_library(fab_ui STATIC)
qt_add_qml_module(fab_ui
    URI FabCAD
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/FabCAD
    RESOURCE_PREFIX /qt/qml
    SOURCES
        src/ui/palette.h
        src/ui/tool.h
        src/ui/tools/toolsupport.cpp
        src/ui/tools/sketchtools.cpp
        src/ui/tools/protools.cpp
        src/ui/tools/modifytools.cpp
        src/ui/layersmodel.h         src/ui/layersmodel.cpp
        src/ui/constraintsmodel.h    src/ui/constraintsmodel.cpp
        src/ui/documentcontroller.h  src/ui/documentcontroller.cpp
        src/ui/cadcanvasitem.h       src/ui/cadcanvasitem.cpp
    QML_FILES
        qml/Main.qml
        qml/EInkButton.qml
        qml/NumericKeypadPopover.qml
        qml/LayersColorDrawer.qml
        qml/ConstraintsPanel.qml
        qml/FileExportModal.qml
)
target_include_directories(fab_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/ui)
target_link_libraries(fab_ui PUBLIC fab_core fab_io fab_input Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
target_compile_definitions(fab_ui PUBLIC FAB_VERSION="${PROJECT_VERSION}")
if(NOT MSVC)
    target_compile_options(fab_ui PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

qt_add_executable(fabcad src/main.cpp)
target_link_libraries(fabcad PRIVATE fab_ui fab_uiplugin Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)
target_compile_definitions(fabcad PRIVATE FAB_VERSION="${PROJECT_VERSION}")
set_target_properties(fabcad PROPERTIES
    OUTPUT_NAME "fabcad"
    MACOSX_BUNDLE OFF
)

install(TARGETS fabcad RUNTIME DESTINATION /home/root/fabcad)
