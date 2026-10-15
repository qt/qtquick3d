# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

#####################################################################
## tst_scenedescv2import Test:
#####################################################################

if(NOT QT_BUILD_STANDALONE_TESTS AND NOT QT_BUILDING_QT)
    cmake_minimum_required(VERSION 3.16)
    project(tst_scenedescv2import LANGUAGES CXX)
    find_package(Qt6BuildInternals REQUIRED COMPONENTS STANDALONE_TEST)
endif()

# dummy_imports.qml lets androiddeployqt find the QML modules the test only
# imports from C++.
qt_internal_add_test(tst_scenedescv2import
    SOURCES
        tst_scenedescv2import.cpp
    LIBRARIES
        Qt::Gui
        Qt::Qml
        Qt::Quick
        Qt::Quick3D
        Qt::Quick3DPrivate
        Qt::Quick3DRuntimeRenderPrivate
        Qt::Quick3DUtilsPrivate
        Qt::Quick3DAssetImportPrivate
        Qt::Quick3DAssetUtilsPrivate
    TESTDATA "dummy_imports.qml"
)

# The assets belong to other tests, so they are not TESTDATA (which cannot be
# found outside the test's directory where it is built in, as on Android).
# The test extracts them instead.
file(GLOB_RECURSE test_assets
    ${CMAKE_CURRENT_SOURCE_DIR}/../../quick3d_visual/runtimeloader/data/*
    ${CMAKE_CURRENT_SOURCE_DIR}/../../assetimport/resources/*)
set_source_files_properties(${test_assets} PROPERTIES QT_SKIP_QUICKCOMPILER TRUE)
qt_internal_add_resource(tst_scenedescv2import "test_assets"
    PREFIX "/assets"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    FILES ${test_assets}
)

if(NOT BUILD_SHARED_LIBS)
    target_link_libraries(tst_scenedescv2import PRIVATE
        Qt6::qtquick2plugin
        Qt6::qquick3dplugin
    )
endif()
