# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

if(NOT QT_BUILD_STANDALONE_TESTS AND NOT QT_BUILDING_QT)
    cmake_minimum_required(VERSION 3.16)
    project(manual_test_shaderdraw LANGUAGES CXX)
    find_package(Qt6BuildInternals REQUIRED COMPONENTS STANDALONE_TEST)
endif()

qt_standard_project_setup(REQUIRES 6.8)

if(NOT QT_FEATURE_developer_build)
    message(WARNING "Skipping manual test shaderdraw, requires developer build")
    return()
endif()

qt_internal_add_manual_test(manual_test_shaderdraw
    GUI
    SOURCES
        main.cpp
    LIBRARIES
        Qt::Gui
        Qt::Quick
        Qt::Quick3D
)

qt_add_qml_module(manual_test_shaderdraw
    URI io.qt.tests.manual.shaderdraw
    VERSION 1.0
    QML_FILES
        Main.qml
    RESOURCES
        shapes.vert
        shapes.frag
        terrain.vert
        terrain.frag
    NO_CACHEGEN
)
