// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick3D
import QtQuick

// Scissor combined with the passes that draw fullscreen quads into their own
// targets: shadow maps (incl. point light atlas), reflection probe skybox and SSAO.
Rectangle {
    width: 800
    height: 480
    color: Qt.rgba(1, 1, 1, 1)

    View3D {
        anchors.fill: parent
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.SkyBox
            lightProbe: Texture {
                source: "../shared/maps/OpenfootageNET_lowerAustria01-1024.hdr"
            }
            aoStrength: 100
            aoDistance: 10
            aoSoftness: 50
            scissorRect: Qt.rect(150, 60, 450, 320)
        }

        camera: PerspectiveCamera {
            position: Qt.vector3d(0, 250, 600)
            eulerRotation.x: -20
            clipFar: 5000
        }

        DirectionalLight {
            eulerRotation.x: -60
            eulerRotation.y: -30
            brightness: 0.5
            castsShadow: true
            shadowFactor: 75
        }

        PointLight {
            position: Qt.vector3d(-150, 200, 100)
            brightness: 2
            castsShadow: true
            shadowFactor: 75
        }

        SpotLight {
            position: Qt.vector3d(200, 300, 100)
            eulerRotation.x: -70
            brightness: 2
            coneAngle: 60
            innerConeAngle: 40
            castsShadow: true
            shadowFactor: 75
        }

        ReflectionProbe {
            boxSize: Qt.vector3d(2000, 2000, 2000)
            refreshMode: ReflectionProbe.EveryFrame
        }

        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(12, 12, 1)
            receivesShadows: true
            materials: PrincipledMaterial {
                baseColor: "#c0c0c0"
                roughness: 0.6
            }
        }

        Model {
            source: "#Sphere"
            position: Qt.vector3d(-120, 60, 50)
            scale: Qt.vector3d(1.2, 1.2, 1.2)
            castsShadows: true
            receivesReflections: true
            materials: PrincipledMaterial {
                baseColor: "white"
                metalness: 1.0
                roughness: 0.05
            }
        }

        Model {
            source: "#Cube"
            position: Qt.vector3d(80, 50, 0)
            eulerRotation.y: 30
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#4080ff"
            }
        }

        Model {
            source: "#Cylinder"
            position: Qt.vector3d(250, 75, -100)
            scale: Qt.vector3d(0.8, 1.5, 0.8)
            castsShadows: true
            materials: PrincipledMaterial {
                baseColor: "#ff8040"
            }
        }
    }
}
