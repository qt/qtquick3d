# Copyright (C) 2026 The Qt Company Ltd.
# SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

cmake_minimum_required(VERSION 3.16)
project(skymaterial LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Quick3D Concurrent)

qt_standard_project_setup()

qt_add_executable(skymaterial
    main.cpp
    cloudnoisetexturedata.cpp
    cloudnoisetexturedata.h
)

set_target_properties(skymaterial PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)

target_link_libraries(skymaterial PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Quick3D
    Qt6::Concurrent
)

qt_add_qml_module(skymaterial
    URI Example
    VERSION 1.0
    QML_FILES
        main.qml
        AdvancedSky.qml
        SettingsPane.qml
    RESOURCES
        advancedsky.frag
        sliders.svg
        skytexture.frag
        transmittance.frag
    NO_RESOURCE_TARGET_PATH
)

install(TARGETS skymaterial
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_qml_app_script(
    TARGET skymaterial
    OUTPUT_SCRIPT deploy_script
    MACOS_BUNDLE_POST_BUILD
    NO_UNSUPPORTED_PLATFORM_ERROR
    DEPLOY_USER_QML_MODULES_ON_UNSUPPORTED_PLATFORM
)
install(SCRIPT ${deploy_script})
