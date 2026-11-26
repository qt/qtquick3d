// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// Instances with automatic level of detail that are outside of the view are not drawn
// when the camera has frustumCullingEnabled set.
//
// Each half of the window shows the same scene: a white instance that is in view, on
// the left, and a red one whose position is far outside of the view, on the right. The
// vertex shader draws the red instance 960 units to the left of its position, which
// puts it in view, right of the white one. The culling uses the position, so the red
// instance is only drawn on the left half, where the camera does not cull. Its level is
// the same as that of the white one, as the level follows the depth along the view
// direction, which the two instances share.

Rectangle {
    width: 800
    height: 480
    color: Qt.rgba(0, 0, 0, 1)

    component CulledScene : View3D {
        id: view
        property bool culling

        width: 400
        height: 480

        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
        }

        DirectionalLight {
            eulerRotation.x: -30
            eulerRotation.y: -15
            brightness: 1.5
        }

        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 0, 0)
            clipFar: 50000
            levelOfDetailBias: 0.25
            frustumCullingEnabled: view.culling
        }

        // At z = -150 the edges of the view are at x = +-72.
        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-30, 0, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "white" },
                InstanceListEntry { position: Qt.vector3d(990, 0, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "red"; customData: Qt.vector4d(1, 0, 0, 0) }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            materials: CustomMaterial {
                vertexShader: "AutoLodInstancingCulled.vert"
            }
        }
    }

    CulledScene {
        culling: false
    }

    CulledScene {
        x: 400
        culling: true
    }
}
