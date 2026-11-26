// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

// A CustomMaterial that uses INSTANCE_INDEX gets the row of the instance in the instance table,
// also when the instances are drawn grouped by level of detail. Each instance shows the digit of
// its own level, and the shader moves the odd rows up. The instances are not in the order of
// their distance, so the levels draw them in another order than the table, and the picture
// shows if the index is wrong.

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
            levelOfDetailBias: 1
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(1108, 0, -2400); scale: Qt.vector3d(4.80, 4.80, 4.80); color: "red" },
                InstanceListEntry { position: Qt.vector3d(-139, 0, -300); scale: Qt.vector3d(0.10, 0.10, 0.10); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(185, 0, -1200); scale: Qt.vector3d(1.60, 1.60, 1.60); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-92, 0, -600); scale: Qt.vector3d(0.40, 0.40, 0.40); color: "lime" },
                InstanceListEntry { position: Qt.vector3d(2309, 0, -3000); scale: Qt.vector3d(1.50, 1.50, 1.50); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(-115, 0, -150); scale: Qt.vector3d(0.20, 0.20, 0.20); color: "magenta" }
            ]
        }

        Model {
            source: "../shared/models/lod_digits.mesh"
            instancing: instances
            materials: CustomMaterial {
                vertexShader: "AutoLodInstanceIndex.vert"
            }
        }
    }

    WasdController {
        controlledObject: cam
    }
}
