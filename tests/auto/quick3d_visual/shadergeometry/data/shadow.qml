// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// A ShaderGeometry quad hovering over a plain ground plane. The shadow camera
// is fitted to the casters' bounds, so whether the quad casts a shadow at all
// depends on its geometry declaring bounds.
Item {
    id: root
    width: 400
    height: 400
    property bool declareBounds: true

    View3D {
        anchors.fill: parent
        camera: cam
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }

        PerspectiveCamera { id: cam; y: 420; z: 480; eulerRotation.x: -40 }

        DirectionalLight {
            // Thrown well to one side, so the shadow lands beside the caster
            // rather than under it and a probe can tell them apart.
            eulerRotation: Qt.vector3d(-45, 35, 0)
            brightness: 1.0
            ambientColor: "#303030"
            castsShadow: true
            shadowFactor: 100
            shadowMapQuality: Light.ShadowMapQualityHigh
        }

        Model {                                  // ground
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(8, 8, 1)
            receivesShadows: true
            castsShadows: false
            materials: PrincipledMaterial { baseColor: "#909090" }
        }

        Model {                                  // caster
            geometry: ShaderGeometry {
                vertexCount: 6
                boundsMinimum: root.declareBounds ? Qt.vector3d(-120, 160, -120) : Qt.vector3d(0, 0, 0)
                boundsMaximum: root.declareBounds ? Qt.vector3d(120, 160, 120) : Qt.vector3d(0, 0, 0)
            }
            castsShadows: true
            receivesShadows: false
            materials: CustomMaterial {
                    vertexShader: "caster.vert"
                    fragmentShader: "caster.frag"
                    cullMode: Material.NoCulling
                }
        }
    }
}
