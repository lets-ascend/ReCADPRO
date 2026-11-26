cmake_minimum_required(VERSION 3.21)
project(FabCAD VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FAB_BUILD_TESTS "Build unit tests" ON)
option(FAB_BUILD_APP "Build the Qt Quick application" ON)
option(FAB_DEVICE "Build for the reMarkable Paper Pro (ferrari)" OFF)

# The Paper Pro SDK ships Qt 6. Inside the SDK environment
# (source environment-setup-cortexa53-crypto-remarkable-linux) CMake picks up
# the cross toolchain via $OE_CMAKE_TOOLCHAIN_FILE; see deploy.sh.
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)
if(FAB_BUILD_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Qml Quick)
endif()
qt_standard_project_setup(REQUIRES 6.5)
if(POLICY QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# core: geometry, entities, constraints + solver, quadtree, snapping, modify ops
# ---------------------------------------------------------------------------
add_library(fab_core STATIC
    src/core/units.h            src/core/units.cpp
    src/core/geometry.h         src/core/geometry.cpp
    src/core/entity.h           src/core/entity.cpp
    src/core/constraint.h       src/core/constraint.cpp   src/core/constraintcheck.cpp
    src/core/solver.h           src/core/solver.cpp
    src/core/quadtree.h         src/core/quadtree.cpp
    src/core/intersect.h        src/core/intersect.cpp
    src/core/snapengine.h       src/core/snapengine.cpp
    src/core/modify.h           src/core/modify.cpp
    src/core/document.h         src/core/document.cpp
    src/core/commands.h         src/core/commands.cpp
    src/core/annotations.h      src/core/annotations.cpp
    src/core/expression.h       src/core/expression.cpp
    src/core/preview.h          src/core/preview.cpp
)
target_include_directories(fab_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
target_link_libraries(fab_core PUBLIC Qt6::Core Qt6::Gui)

# ---------------------------------------------------------------------------
# io: .fabcad projects, DXF, SVG/PDF/PNG export, QPainter renderer
# ---------------------------------------------------------------------------
add_library(fab_io STATIC
    src/io/projectio.h          src/io/projectio.cpp
    src/io/dxfwriter.h          src/io/dxfwriter.cpp
    src/io/exporter.h           src/io/exporter.cpp
    src/io/painterrenderer.h    src/io/painterrenderer.cpp
)
target_include_directories(fab_io PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/io)
target_link_libraries(fab_io PUBLIC fab_core)

# ---------------------------------------------------------------------------
# input: raw evdev stylus reader (Linux) + platform-independent decoder
# ---------------------------------------------------------------------------
add_library(fab_input STATIC
    src/input/evdevparser.h       src/input/evdevparser.cpp
    src/input/stylusinputthread.h src/input/stylusinputthread.cpp
)
target_include_directories(fab_input PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/input)
target_link_libraries(fab_input PUBLIC Qt6::Core)

foreach(lib fab_core fab_io fab_input)
    if(NOT MSVC)
        target_compile_options(${lib} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
endforeach()

if(FAB_DEVICE)
    add_compile_definitions(FAB_DEVICE=1)
endif()

if(FAB_BUILD_APP)
    include(src/ui/ui.cmake)
endif()

if(FAB_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# On-device helper: prints the detected pen digitizer, axis ranges and live samples.
add_executable(fabcad-evdev-probe tools/evdevprobe.cpp)
target_link_libraries(fabcad-evdev-probe PRIVATE fab_input)
