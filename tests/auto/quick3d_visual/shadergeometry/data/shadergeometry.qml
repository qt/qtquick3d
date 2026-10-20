// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// vertexCount triangles at fixed horizontal positions, times instanceCount
// rows. White on black, so a pixel probe tells you exactly which were drawn.
Item {
    id: root
    width: 400
    height: 400

    property int vertexCount: 9
    property int primitiveType: ShaderGeometry.Triangles
    property bool instanced: false
    property bool motionVectors: false

    View3D {
        anchors.fill: parent
        camera: cam
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
            temporalAAEnabled: root.motionVectors
            temporalAAMode: SceneEnvironment.TAAMotionVector
        }

        PerspectiveCamera {
            id: cam
            z: 500
        }

        Model {
            geometry: ShaderGeometry {
                vertexCount: root.vertexCount
                primitiveType: root.primitiveType
            }
            instancing: root.instanced ? rows : null
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "quads.vert"
                fragmentShader: "quads.frag"
            }
        }

        ShaderInstancing {
            id: rows
            instanceCount: 3
        }
    }
}
