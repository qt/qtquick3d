// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick3D
import QtQuick

// Direct rendering with a viewport offset in the window, so the scissor and
// the OIT targets have to be rebased from window to layer coordinates.
Item {
    width: 800
    height: 480

    component OitScene: Node {
        DirectionalLight {
        }

        Model {
            source: "#Rectangle"
            position: Qt.vector3d(0, -110, -20)
            scale: Qt.vector3d(3, 3, 1)
            opacity: 0.5
            materials: DefaultMaterial {
                diffuseColor: "red"
            }
        }

        Model {
            source: "#Rectangle"
            position: Qt.vector3d(-90, 90, -10)
            scale: Qt.vector3d(3, 3, 1)
            eulerRotation.z: 120
            opacity: 0.5
            materials: DefaultMaterial {
                diffuseColor: "green"
            }
        }

        Model {
            source: "#Rectangle"
            position: Qt.vector3d(90, 90, 0)
            scale: Qt.vector3d(3, 3, 1)
            eulerRotation.z: 240
            opacity: 0.5
            materials: DefaultMaterial {
                diffuseColor: "blue"
            }
        }
    }

    View3D {
        x: 30
        y: 20
        width: 340
        height: 420
        renderMode: View3D.Underlay
        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
            oitMethod: SceneEnvironment.OITWeightedBlended
            scissorRect: Qt.rect(40, 30, 250, 300)
        }
        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 0, 600)
            clipFar: 1000
        }
        OitScene {
        }
    }

    View3D {
        x: 410
        y: 50
        width: 360
        height: 400
        renderMode: View3D.Underlay
        environment: SceneEnvironment {
            clearColor: Qt.rgba(0, 0, 0, 1)
            backgroundMode: SceneEnvironment.Color
            oitMethod: SceneEnvironment.OITLinkedList
            scissorRect: Qt.rect(40, 30, 250, 300)
        }
        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 0, 600)
            clipFar: 1000
        }
        OitScene {
        }
    }
}
