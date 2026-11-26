// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// A mesh with two subsets that have different numbers of levels of detail: the left
// one is the digits 0 to 9, ten levels, and the right one the letters A to F, six
// levels. Each subset keeps its own distribution of the instances, so the instances
// at the levels 6 to 9 get the digit of the level and still the last letter, F.
//
// There is one instance per level of the digits, placed at a distance in the middle of the
// range of the level. The level follows the size on screen, so the glyphs get smaller from
// left to right.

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
            levelOfDetailBias: 0.25
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-455.2, 0, -661.8); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-509.2, 0, -1534.7); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-187.1, 0, -2075.1); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(251.4, 0, -2532.4); color: "red" },
                InstanceListEntry { position: Qt.vector3d(820.3, 0, -3114.4); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(1576.9, 0, -3862.6); color: "violet" },
                InstanceListEntry { position: Qt.vector3d(2568.8, 0, -4777.1); color: "blue" },
                InstanceListEntry { position: Qt.vector3d(3889.3, 0, -5941.1); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(5658.0, 0, -7437.6); color: "green" },
                InstanceListEntry { position: Qt.vector3d(8840.5, 0, -10305.8); color: "lime" }
            ]
        }

        Model {
            source: "../shared/models/lod_two_subsets.mesh"
            instancing: instances
            materials: [
                PrincipledMaterial {
                    baseColor: "white"
                },
                PrincipledMaterial {
                    baseColor: "#9090ff"
                }
            ]
        }
    }

    WasdController {
        controlledObject: cam
    }
}
