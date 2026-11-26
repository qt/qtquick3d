// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// Two views of one instanced model with automatic level of detail. The views have
// cameras that select different levels for the same instances, and must each draw
// with their own levels, even though they render in the same frame. When the views
// share the per-level instance buffers, one of them draws with the levels and
// instances of the other, with backends that write the buffers when the frame is
// submitted, such as Vulkan.
//
// The scene is like the one in AutoLodInstancing.qml, seen through views of half the
// height. The view on top shows the digits 0 to 9. The camera of the view at the bottom
// has a levelOfDetailBias that is twice as large, which halves the level switch
// distances, so it shows coarser levels for the same instances.

Rectangle {
    width: 800
    height: 480
    color: Qt.rgba(0, 0, 0, 1)

    Node {
        id: sharedScene

        DirectionalLight {
            eulerRotation.x: -30
            eulerRotation.y: -15
            brightness: 1.5
        }

        InstanceList {
            id: instances
            instances: [
                InstanceListEntry { position: Qt.vector3d(-582.5, 0, -391.6); color: "white" },
                InstanceListEntry { position: Qt.vector3d(-713.7, 0, -828.1); color: "yellow" },
                InstanceListEntry { position: Qt.vector3d(-469.9, 0, -1098.3); color: "orange" },
                InstanceListEntry { position: Qt.vector3d(-95.6, 0, -1326.9); color: "red" },
                InstanceListEntry { position: Qt.vector3d(409.6, 0, -1617.9); color: "magenta" },
                InstanceListEntry { position: Qt.vector3d(1120.8, 0, -1992.0); color: "violet" },
                InstanceListEntry { position: Qt.vector3d(2114.5, 0, -2449.3); color: "blue" },
                InstanceListEntry { position: Qt.vector3d(3509.1, 0, -3031.2); color: "cyan" },
                InstanceListEntry { position: Qt.vector3d(5463.8, 0, -3779.5); color: "green" },
                InstanceListEntry { position: Qt.vector3d(9007.3, 0, -5213.6); color: "lime" }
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

    View3D {
        width: 800
        height: 240
        importScene: sharedScene

        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
        }

        camera: PerspectiveCamera {
            clipFar: 50000
            levelOfDetailBias: 0.25
        }
    }

    View3D {
        y: 240
        width: 800
        height: 240
        importScene: sharedScene

        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
        }

        camera: PerspectiveCamera {
            clipFar: 50000
            levelOfDetailBias: 0.5
        }
    }
}
