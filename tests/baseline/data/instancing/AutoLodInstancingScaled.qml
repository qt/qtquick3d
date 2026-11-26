// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// The automatic per-instance level of detail for a model with a non-uniform scale.
//
// This is the AutoLodInstancing.qml scene with the model scaled by 3 along x. The scale
// of a Model applies to each instance in its own space, so it makes the digits wider
// but does not move the instances. The instances are scaled by a third along x, which
// makes them as wide as they are in AutoLodInstancing.qml, so the instances are drawn with
// a scale of 1 and get the same levels. The level switch distances follow that combined
// scale and not the largest scale of the model, so the picture is the same.
//
// The camera culls the instances outside of the view, and none of them may be culled.
// Both the levels and the culling depend on the instances being placed like the
// renderer draws them, and not transformed by the scale of the model.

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
            levelOfDetailBias: 0.5
            frustumCullingEnabled: true
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-272.1, 0, -391.6); scale: Qt.vector3d(0.3333, 1, 1); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-285.2, 0, -828.1); scale: Qt.vector3d(0.3333, 1, 1); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-114.4, 0, -1098.3); scale: Qt.vector3d(0.3333, 1, 1); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(113.4, 0, -1326.9); scale: Qt.vector3d(0.3333, 1, 1); color: "red" },
                InstanceListEntry { position: Qt.vector3d(405.2, 0, -1617.9); scale: Qt.vector3d(0.3333, 1, 1); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(790.6, 0, -1992.0); scale: Qt.vector3d(0.3333, 1, 1); color: "violet" },
                InstanceListEntry { position: Qt.vector3d(1294.8, 0, -2449.3); scale: Qt.vector3d(0.3333, 1, 1); color: "blue" },
                InstanceListEntry { position: Qt.vector3d(1965.4, 0, -3031.2); scale: Qt.vector3d(0.3333, 1, 1); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(2864.1, 0, -3779.5); scale: Qt.vector3d(0.3333, 1, 1); color: "green" },
                InstanceListEntry { position: Qt.vector3d(4476.8, 0, -5213.6); scale: Qt.vector3d(0.3333, 1, 1); color: "lime" }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            scale: Qt.vector3d(3, 1, 1)
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
