// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// instanceCount squares of a #Rectangle mesh in a row, placed by the vertex
// shader from INSTANCE_INDEX alone. White on black, so a pixel probe tells you
// exactly which instances were drawn.
Item {
    id: root
    width: 400
    height: 400

    property int instanceCount: 3
    property bool motionVectors: false
    property bool shaded: false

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
            source: "#Rectangle"
            instancing: ShaderInstancing { instanceCount: root.instanceCount }
            materials: root.shaded ? shadedMaterial : unshadedMaterial
        }

        CustomMaterial {
            id: unshadedMaterial
            shadingMode: CustomMaterial.Unshaded
            vertexShader: "placement.vert"
            fragmentShader: "placement.frag"
        }

        CustomMaterial {
            id: shadedMaterial
            vertexShader: "shaded.vert"
            fragmentShader: "shaded.frag"
        }
    }
}
