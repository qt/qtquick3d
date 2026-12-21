# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

cmake_minimum_required(VERSION 3.16)
project(clusteredlighting LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Quick3D)

qt_standard_project_setup()

qt_add_executable(clusteredlighting
    main.cpp
)

set_target_properties(clusteredlighting PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)

target_link_libraries(clusteredlighting PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Quick3D
)

qt_add_qml_module(clusteredlighting
    URI Example
    VERSION 1.0
    QML_FILES
        main.qml
        SettingsPane.qml
        CustomLightingMaterial.qml
    SOURCES
        customlightdata.h customlightdata.cpp
    RESOURCES
        cluster_shader.comp
        assignment_shader.comp
        fog_effect.frag
        custom_lighting.frag
        custom_lighting.vert
        custom_lighting_instanced.vert
        sliders.svg
        asteroid.mesh
    NO_RESOURCE_TARGET_PATH
    IMPORTS
        QtQuick3D
)

install(TARGETS clusteredlighting
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_qml_app_script(
    TARGET clusteredlighting
    OUTPUT_SCRIPT deploy_script
    MACOS_BUNDLE_POST_BUILD
    NO_UNSUPPORTED_PLATFORM_ERROR
    DEPLOY_USER_QML_MODULES_ON_UNSUPPORTED_PLATFORM
)
install(SCRIPT ${deploy_script})
