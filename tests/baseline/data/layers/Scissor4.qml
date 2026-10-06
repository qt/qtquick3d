// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick3D
import QtQuick

// SSAO in direct rendering with a viewport offset in the window, so the AO
// pass has to render into its own target with an origin-zero viewport.
// One view with a scissor, one without.
Item {
    width: 800
    height: 480

    component AoScene: Node {
        DirectionalLight {
            eulerRotation.x: -50
            eulerRotation.y: -30
        }

        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(10, 10, 1)
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }

        Model {
            source: "#Cube"
            position: Qt.vector3d(-70, 50, 0)
            eulerRotation.y: 30
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }

        Model {
            source: "#Cube"
            position: Qt.vector3d(70, 50, 60)
            eulerRotation.y: -20
            materials: PrincipledMaterial {
                baseColor: "white"
            }
        }

        Model {
            source: "#Sphere"
            position: Qt.vector3d(20, 40, -100)
            scale: Qt.vector3d(0.8, 0.8, 0.8)
            materials: PrincipledMaterial {
                baseColor: "white"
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
            clearColor: Qt.rgba(0.2, 0.2, 0.3, 1)
            backgroundMode: SceneEnvironment.Color
            aoStrength: 100
            aoDistance: 10
            aoSoftness: 50
            scissorRect: Qt.rect(40, 30, 250, 300)
        }
        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 300, 400)
            eulerRotation.x: -35
            clipFar: 2000
        }
        AoScene {
        }
    }

    View3D {
        x: 410
        y: 50
        width: 360
        height: 400
        renderMode: View3D.Underlay
        environment: SceneEnvironment {
            clearColor: Qt.rgba(0.2, 0.2, 0.3, 1)
            backgroundMode: SceneEnvironment.Color
            aoStrength: 100
            aoDistance: 10
            aoSoftness: 50
        }
        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 300, 400)
            eulerRotation.x: -35
            clipFar: 2000
        }
        AoScene {
        }
    }
}
