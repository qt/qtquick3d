# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: BSD-3-Clause

if(NOT QT_BUILD_STANDALONE_TESTS AND NOT QT_BUILDING_QT)
    cmake_minimum_required(VERSION 3.16)
    project(tst_qssgrhiresourcehandle LANGUAGES CXX)
    find_package(Qt6BuildInternals REQUIRED COMPONENTS STANDALONE_TEST)
endif()

#####################################################################
## rhiresourcehandle Test:
#####################################################################

qt_internal_add_test(tst_qssgrhiresourcehandle
    SOURCES
        tst_qssgrhiresourcehandle.cpp
    LIBRARIES
        Qt::Gui
        Qt::GuiPrivate
        Qt::Quick3DRuntimeRenderPrivate
)
