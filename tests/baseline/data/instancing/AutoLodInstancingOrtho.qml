// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// With an orthographic camera the distance does not change the size of an object
// on screen, but the scale and the magnification of the camera do, and the level
// of detail follows them.
//
// The upper row is ten single models, each drawn at a size in the middle of the
// range of one level, which shows the digits 0 to 9 at a device pixel ratio of 1.
// The lower row is one instanced model with an instance of the same size on screen
// under each of them, made of a scale of 0.5 on the model and twice the scale of
// the single model on the instance. The instances are at different distances from
// the camera, which must not change their level, and the lower row must show the
// same digits as the upper one.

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

        camera: OrthographicCamera {
            id: cam
            position: Qt.vector3d(0, 0, 1000)
            clipFar: 100000
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(-228, 110, 0)
            scale: Qt.vector3d(0.85, 0.85, 0.85)
            materials: PrincipledMaterial { baseColor: "white" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(-109, 110, 0)
            scale: Qt.vector3d(0.55, 0.55, 0.55)
            materials: PrincipledMaterial { baseColor: "yellow" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(-25, 110, 0)
            scale: Qt.vector3d(0.39, 0.39, 0.39)
            materials: PrincipledMaterial { baseColor: "orange" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(42, 110, 0)
            scale: Qt.vector3d(0.315, 0.315, 0.315)
            materials: PrincipledMaterial { baseColor: "red" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(99, 110, 0)
            scale: Qt.vector3d(0.255, 0.255, 0.255)
            materials: PrincipledMaterial { baseColor: "magenta" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(147, 110, 0)
            scale: Qt.vector3d(0.205, 0.205, 0.205)
            materials: PrincipledMaterial { baseColor: "violet" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(189, 110, 0)
            scale: Qt.vector3d(0.165, 0.165, 0.165)
            materials: PrincipledMaterial { baseColor: "blue" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(225, 110, 0)
            scale: Qt.vector3d(0.13, 0.13, 0.13)
            materials: PrincipledMaterial { baseColor: "cyan" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(257, 110, 0)
            scale: Qt.vector3d(0.105, 0.105, 0.105)
            materials: PrincipledMaterial { baseColor: "green" }
        }
        Model {
            source: "../shared/models/lod_digits.mesh"
            position: Qt.vector3d(284, 110, 0)
            scale: Qt.vector3d(0.075, 0.075, 0.075)
            materials: PrincipledMaterial { baseColor: "lime" }
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-228, -110, 0); scale: Qt.vector3d(1.7, 1.7, 1.7); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-109, -110, -3000); scale: Qt.vector3d(1.1, 1.1, 1.1); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-25, -110, -500); scale: Qt.vector3d(0.78, 0.78, 0.78); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(42, -110, -20000); scale: Qt.vector3d(0.63, 0.63, 0.63); color: "red" },
                InstanceListEntry { position: Qt.vector3d(99, -110, -1500); scale: Qt.vector3d(0.51, 0.51, 0.51); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(147, -110, -8000); scale: Qt.vector3d(0.41, 0.41, 0.41); color: "violet" },
                InstanceListEntry { position: Qt.vector3d(189, -110, -250); scale: Qt.vector3d(0.33, 0.33, 0.33); color: "blue" },
                InstanceListEntry { position: Qt.vector3d(225, -110, -60000); scale: Qt.vector3d(0.26, 0.26, 0.26); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(257, -110, -4000); scale: Qt.vector3d(0.21, 0.21, 0.21); color: "green" },
                InstanceListEntry { position: Qt.vector3d(284, -110, -12000); scale: Qt.vector3d(0.15, 0.15, 0.15); color: "lime" }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            scale: Qt.vector3d(0.5, 0.5, 0.5)
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
