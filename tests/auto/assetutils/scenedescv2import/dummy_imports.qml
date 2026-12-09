// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Lets qmlimportscanner (and thus androiddeployqt) discover the QML modules
// the test only imports from C++ via QQmlComponent::setData().

import QtQuick
import QtQuick3D
import QtQuick3D.AssetUtils
import QtQuick.Timeline

QtObject { }
