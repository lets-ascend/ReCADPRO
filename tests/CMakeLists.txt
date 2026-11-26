find_package(Qt6 REQUIRED COMPONENTS Test)

set(FAB_TEST_ENV "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

function(fab_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE fab_core fab_io fab_input Qt6::Test)
    target_compile_definitions(${name} PRIVATE FAB_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    set_target_properties(${name} PROPERTIES MACOSX_BUNDLE OFF)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "${FAB_TEST_ENV}")
endfunction()

# core
fab_add_test(tst_units)
fab_add_test(tst_document)
fab_add_test(tst_commands)
fab_add_test(tst_quadtree)
fab_add_test(tst_snap)
fab_add_test(tst_intersect)
fab_add_test(tst_modify)
fab_add_test(tst_solver)
fab_add_test(tst_expression)
fab_add_test(tst_annotations)
# io
fab_add_test(tst_projectio)
fab_add_test(tst_dxf)
fab_add_test(tst_export)
# input
fab_add_test(tst_evdev)

if(FAB_BUILD_APP)
    qt_add_executable(tst_qml_smoke tst_qml_smoke.cpp)
    target_link_libraries(tst_qml_smoke PRIVATE fab_uiplugin Qt6::Test Qt6::Quick)
    set_target_properties(tst_qml_smoke PROPERTIES MACOSX_BUNDLE OFF)
    add_test(NAME tst_qml_smoke COMMAND tst_qml_smoke)
    set_tests_properties(tst_qml_smoke PROPERTIES ENVIRONMENT "${FAB_TEST_ENV}")
endif()
