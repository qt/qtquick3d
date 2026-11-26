// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// The AutoLodInstancing.qml scene with semi-transparent instances, drawn with weighted blended
// order independent transparency. lod_digits.mesh draws level N as the digit N, and there is
// one instance per level, 0 to 9, on a row from left to right.
//
// Order independent transparency needs no depth sorted instance table, so the instances keep
// the automatic per-instance level: the picture shows the digits 0 to 9, semi-transparent.
// A depth sorted table would keep one level for all of them, see AutoLodInstancingSorted.qml.

Rectangle {
    width: 800
    height: 480
    color: Qt.rgba(0, 0, 0, 1)

    View3D {
        anchors.fill: parent

        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
            oitMethod: SceneEnvironment.OITWeightedBlended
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
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-272.1, 0, -391.6); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-285.2, 0, -828.1); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-114.4, 0, -1098.3); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(113.4, 0, -1326.9); color: "red" },
                InstanceListEntry { position: Qt.vector3d(405.2, 0, -1617.9); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(790.6, 0, -1992.0); color: "violet" },
                InstanceListEntry { position: Qt.vector3d(1294.8, 0, -2449.3); color: "blue" },
                InstanceListEntry { position: Qt.vector3d(1965.4, 0, -3031.2); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(2864.1, 0, -3779.5); color: "green" },
                InstanceListEntry { position: Qt.vector3d(4476.8, 0, -5213.6); color: "lime" }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            opacity: 0.5
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
