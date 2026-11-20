// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// LodRangeCameraAtOrigin.qml with the models in a node that is moved and turned
// around: the instance table holds the mirrored positions, 800 units farther,
// and the node brings them to where the instances are in that scene. The
// instancingLodMin/Max distances are measured where the instances are
// drawn, so this has to look the same: the near ones red, the far ones blue.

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

        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 0, 0)
            clipFar: 10000
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(250, 0, 1300); },
                InstanceListEntry { position: Qt.vector3d(100, 0, 1300); },
                InstanceListEntry { position: Qt.vector3d(-300, 0, 2800); scale: Qt.vector3d(4, 4, 4) },
                InstanceListEntry { position: Qt.vector3d(-900, 0, 2800); scale: Qt.vector3d(4, 4, 4) }
            ]
        }

        Node {
            position: Qt.vector3d(0, 0, 800)
            eulerRotation.y: 180

            Model {
                source: "#Cube"
                instancing: instances
                instancingLodMin: 0
                instancingLodMax: 1000
                materials: DefaultMaterial {
                    diffuseColor: "red"
                    lighting: DefaultMaterial.NoLighting
                }
            }

            Model {
                source: "#Cube"
                instancing: instances
                instancingLodMin: 1000
                materials: DefaultMaterial {
                    diffuseColor: "blue"
                    lighting: DefaultMaterial.NoLighting
                }
            }
        }
    }
}
