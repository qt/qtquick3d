// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// Four instances in a row, each colored by its INSTANCE_INDEX, the row in the table: red, green,
// blue and white from left to right. The instances get nearer to the camera from right to left,
// so depth sorting draws them in the reverse order of the table. instancingLodMin leaves out the
// leftmost one, the nearest, so the model draws only the other three. Without instancing, the
// model is drawn once in the middle, as the only instance, row 0. swapped swaps the places of
// the first and the last row. shared adds a model below with the same table and a range.
Item {
    id: root
    width: 400
    height: 400

    property bool sorting: false
    property bool ranged: false
    property bool instanced: true
    property bool swapped: false
    property bool shared: false

    View3D {
        anchors.fill: parent
        camera: camera
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }

        // Magnification 1 maps one world unit to one logical pixel.
        OrthographicCamera { id: camera; z: 1000 }

        InstanceList {
            id: instances
            depthSortingEnabled: root.sorting
            instances: [
                InstanceListEntry {
                    position: root.swapped ? Qt.vector3d(150, 0, -150) : Qt.vector3d(-150, 0, 150)
                    scale: Qt.vector3d(0.5, 0.5, 0.5)
                },
                InstanceListEntry { position: Qt.vector3d(-50, 0, 50); scale: Qt.vector3d(0.5, 0.5, 0.5) },
                InstanceListEntry { position: Qt.vector3d(50, 0, -50); scale: Qt.vector3d(0.5, 0.5, 0.5) },
                InstanceListEntry {
                    position: root.swapped ? Qt.vector3d(-150, 0, 150) : Qt.vector3d(150, 0, -150)
                    scale: Qt.vector3d(0.5, 0.5, 0.5)
                }
            ]
        }

        Model {
            source: "#Cube"
            instancing: root.instanced ? instances : null
            // The distances from the camera are about 863, 951, 1051 and 1160.
            instancingLodMin: root.ranged ? 900 : -1
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: root.instanced ? "instanceindex.vert" : "instanceindexnotinstanced.vert"
                fragmentShader: "instanceindex.frag"
            }
        }

        Model {
            visible: root.shared
            // Within each instance, so scaled by it: 100 below the other model.
            y: -200
            source: "#Cube"
            instancing: instances
            instancingLodMin: 900
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "instanceindex.vert"
                fragmentShader: "instanceindex.frag"
            }
        }
    }
}
