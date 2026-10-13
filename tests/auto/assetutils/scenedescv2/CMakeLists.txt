# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

#####################################################################
## tst_scenedescv2 Test:
#####################################################################

if(NOT QT_BUILD_STANDALONE_TESTS AND NOT QT_BUILDING_QT)
    cmake_minimum_required(VERSION 3.16)
    project(tst_scenedescv2 LANGUAGES CXX)
    find_package(Qt6BuildInternals REQUIRED COMPONENTS STANDALONE_TEST)
endif()

file(GLOB_RECURSE test_data_glob
    RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
    data/*)
list(APPEND test_data ${test_data_glob})
# Lets androiddeployqt find the QML modules the test only imports from C++.
list(APPEND test_data dummy_imports.qml)

qt_internal_add_test(tst_scenedescv2
    SOURCES
        tst_scenedescv2.cpp
    LIBRARIES
        Qt::Gui
        Qt::Qml
        Qt::Quick3D
        Qt::Quick
        Qt::Quick3DPrivate
        Qt::Quick3DRuntimeRenderPrivate
        Qt::Quick3DUtilsPrivate
        Qt::Quick3DAssetUtilsPrivate
    TESTDATA ${test_data}
)

# The test loads "import QtQuick3D" via QQmlComponent at runtime, which the
# import scanner cannot discover from the C++ sources. In static builds the
# corresponding QML plugins must be linked in explicitly (paired with the
# Q_IMPORT_QML_PLUGIN calls in the test source).
if(NOT BUILD_SHARED_LIBS)
    target_link_libraries(tst_scenedescv2 PRIVATE
        Qt6::qtquick2plugin
        Qt6::qquick3dplugin
    )
endif()
