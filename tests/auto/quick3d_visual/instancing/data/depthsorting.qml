// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// Two models share a depth sorted table of a red and a blue half transparent slab,
// one behind the other. Drawn back to front, the near one dominates the blended color.
// The left model has the red slab in front. The right one is turned around, which
// puts the blue slab in front, so it needs the opposite order from the same table.
// Both are moved away from the camera, as a translation must not change the order.
// Setting turned swaps which of them is turned around. Setting swappedColors switches them
// to a table that has the colors the other way around.
Item {
    id: root
    width: 400
    height: 400

    property bool turned: false
    property bool swappedColors: false
    property bool sorting: true
    property Model leftModel: leftModel
    property Model rightModel: rightModel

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
            id: slabs
            depthSortingEnabled: root.sorting
            instances: [
                InstanceListEntry {
                    position: Qt.vector3d(0, 0, 50)
                    scale: Qt.vector3d(1, 1, 0.1)
                    color: "red"
                },
                InstanceListEntry {
                    position: Qt.vector3d(0, 0, -50)
                    scale: Qt.vector3d(1, 1, 0.1)
                    color: "blue"
                }
            ]
        }

        InstanceList {
            id: swappedSlabs
            depthSortingEnabled: root.sorting
            instances: [
                InstanceListEntry {
                    position: Qt.vector3d(0, 0, 50)
                    scale: Qt.vector3d(1, 1, 0.1)
                    color: "blue"
                },
                InstanceListEntry {
                    position: Qt.vector3d(0, 0, -50)
                    scale: Qt.vector3d(1, 1, 0.1)
                    color: "red"
                }
            ]
        }

        component SlabModel : Model {
            source: "#Cube"
            instancing: root.swappedColors ? swappedSlabs : slabs
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                opacity: 0.5
            }
        }

        Node {
            position: Qt.vector3d(-100, 0, -500)
            eulerRotation.y: root.turned ? 180 : 0
            SlabModel { id: leftModel }
        }

        Node {
            position: Qt.vector3d(100, 0, -500)
            eulerRotation.y: root.turned ? 0 : 180
            SlabModel { id: rightModel }
        }
    }
}
