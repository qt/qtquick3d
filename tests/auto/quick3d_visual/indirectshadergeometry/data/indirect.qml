// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D

// A ComputePass writes three draw commands, 'commandStride' bytes apart, and
// the Model draws the ones that offset, drawCount and stride select. The
// triangles are white on black, so a pixel probe tells you which vertex and
// instance counts reached the GPU.
Item {
    id: root
    width: 400
    height: 400

    property var vertexCounts: [9, 0, 0]
    property int instanceCount: 1
    property int commandStride: 16
    property int offset: 0
    property int drawCount: 1
    property bool hasBuffer: true
    // -1 for no ShaderInstancing.
    property int shaderInstanceCount: -1

    View3D {
        anchors.fill: parent
        camera: cam
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }

        PerspectiveCamera {
            id: cam
            z: 500
        }

        ShaderStorageBuffer {
            id: argsBuffer
            size: 3 * 32
        }

        ComputePass {
            computeShader: "commands.comp"
            commands: [ Dispatch { groupCountX: 1 } ]
            property ShaderStorageBuffer args: argsBuffer
            property int count0: root.vertexCounts[0]
            property int count1: root.vertexCounts[1]
            property int count2: root.vertexCounts[2]
            property int instances: root.instanceCount
            property int strideUints: root.commandStride / 4
        }

        Model {
            geometry: IndirectShaderGeometry {
                buffer: root.hasBuffer ? argsBuffer : null
                offset: root.offset
                drawCount: root.drawCount
                stride: root.commandStride
            }
            instancing: root.shaderInstanceCount >= 0 ? shaderInstancing : null
            ShaderInstancing {
                id: shaderInstancing
                instanceCount: Math.max(root.shaderInstanceCount, 0)
            }
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "quads.vert"
                fragmentShader: "quads.frag"
            }
        }
    }
}
