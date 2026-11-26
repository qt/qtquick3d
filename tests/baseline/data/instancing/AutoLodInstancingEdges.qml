// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// Instances with automatic level of detail that are only partly in view. The centre of
// each one is just outside of the edge of the screen, but a part of the digit is inside,
// so none of them may be culled. There is a digit at each edge, and one in the middle.
// The camera has frustumCullingEnabled set, which culls the instances outside of the view.
//
// The instances are scaled down, and the low levelOfDetailBias of the camera makes the
// level switch distances long enough for them all to be the original, "0".

Rectangle {
    width: 800
    height: 480
    color: Qt.rgba(0, 0, 0, 1)

    View3D {
        anchors.fill: parent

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
            id: cam
            position: Qt.vector3d(0, 0, 0)
            clipFar: 50000
            levelOfDetailBias: 0.05
            frustumCullingEnabled: true
        }

        // At z = -150 the edges of the view are at x = +-144 and y = +-87.
        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(150, 0, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-150, 0, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(0, 90, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "red" },
                InstanceListEntry { position: Qt.vector3d(0, -90, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(0, 0, -150); scale: Qt.vector3d(0.2, 0.2, 0.2); color: "white" }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
