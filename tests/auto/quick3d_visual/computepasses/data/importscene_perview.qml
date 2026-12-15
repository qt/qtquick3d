// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Two View3Ds import a Node with the content they share, and each declares
// its own ComputePass, buffer, and quad (ImportScenePerView.qml). Each quad
// shows the cameras its pass executed with: red for viewA's (x < 0), green
// for viewB's (x > 0), yellow for both.

import QtQuick
import QtQuick3D

Item {
    id: root
    width: 400
    height: 200

    property int renderMode: View3D.Offscreen

    Node {
        id: sharedScene
        DirectionalLight { }
    }

    View3D {
        x: 0
        width: 200
        height: 200
        renderMode: root.renderMode
        importScene: sharedScene
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        PerspectiveCamera {
            position: Qt.vector3d(-1, 0, 300)
        }
        ImportScenePerView { }
    }

    View3D {
        x: 200
        width: 200
        height: 200
        renderMode: root.renderMode
        importScene: sharedScene
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            tonemapMode: SceneEnvironment.TonemapModeNone
        }
        PerspectiveCamera {
            position: Qt.vector3d(1, 0, 300)
        }
        ImportScenePerView { }
    }
}
