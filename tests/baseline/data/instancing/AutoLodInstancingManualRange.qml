// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// Two models share an instance table and each draw the instances in a range of
// distances from the camera. The near model does not set instancingLodFactor, so
// its instances get the automatic per-instance level, selected among the instances
// in its range, with coarser digits the farther they are. The far model
// sets instancingLodFactor to 1, which turns the automatic selection off, so its
// instances all show the coarsest level, "9". Every instance is drawn once: a digit
// drawn on top of another one would mean that an instance was drawn by both models.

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
            position: Qt.vector3d(0, 0, 50)
            clipFar: 50000
            levelOfDetailBias: 0.5
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-277.4, 0, -334.7); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-205.0, 0, -606.1); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-69.9, 0, -919.5); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(342.6, 0, -2325.4); color: "red" },
                InstanceListEntry { position: Qt.vector3d(1191.3, 0, -2703.3); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(2105.7, 0, -2869.9); color: "cyan" }
            ]
        }

        // Near range, the automatic level of each instance
        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            instancingLodMin: 0
            instancingLodMax: 1800
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }

        // Far range, the coarsest level
        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            instancingLodMin: 1800
            instancingLodFactor: 1
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
