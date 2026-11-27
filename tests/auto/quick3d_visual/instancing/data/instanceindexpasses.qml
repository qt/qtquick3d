// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// Four instances that the vertex shader places by their INSTANCE_INDEX, rows 0 to 3 from left to
// right, so a pass with another INSTANCE_INDEX draws them elsewhere. instancingLodMin leaves out
// row 0, the nearest, so the draw call numbers the others 0 to 2. With shadows, a light casts the
// shadows of the instances onto a floor. With depthTexture, a quad in front shows where the depth
// texture has the instances.
Item {
    id: root
    width: 400
    height: 400

    property bool shadows: false
    property bool depthTexture: false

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
            // The distances from the camera are 850, 950, 1050 and 1150.
            instances: [
                InstanceListEntry { position: Qt.vector3d(0, 0, 150) },
                InstanceListEntry { position: Qt.vector3d(0, 0, 50) },
                InstanceListEntry { position: Qt.vector3d(0, 0, -50) },
                InstanceListEntry { position: Qt.vector3d(0, 0, -150) }
            ]
        }

        Model {
            source: "#Cube"
            instancing: instances
            instancingLodMin: 900
            materials: CustomMaterial {
                property real rowY: root.shadows ? 100 : 0
                vertexShader: "instanceindexpasses.vert"
            }
        }

        DirectionalLight {
            visible: root.shadows
            castsShadow: true
            eulerRotation.x: -30
        }

        Model {
            visible: root.shadows
            source: "#Rectangle"
            z: -200
            scale: Qt.vector3d(4, 4, 1)
            materials: PrincipledMaterial { baseColor: "white" }
        }

        Model {
            visible: root.depthTexture
            source: "#Rectangle"
            z: 500
            scale: Qt.vector3d(4, 4, 1)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                // Blended, so that the quad itself is not in the depth texture.
                sourceBlend: CustomMaterial.One
                destinationBlend: CustomMaterial.Zero
                fragmentShader: "instanceindexdepth.frag"
            }
        }
    }
}
