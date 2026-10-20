// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import IndirectTest

// The draw command comes from the CPU through ShaderStorageBufferData
// instead of from a compute shader.
Item {
    id: root
    width: 400
    height: 400

    // Referenced by nothing but the geometry, so it only gets a backend node
    // through IndirectShaderGeometry.buffer.
    property ShaderStorageBuffer commandBuffer: ShaderStorageBuffer {
        bufferData: DrawCommand { vertexCount: 6 }
    }
    property bool hasBuffer: true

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

        Model {
            geometry: IndirectShaderGeometry {
                buffer: root.hasBuffer ? root.commandBuffer : null
            }
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                vertexShader: "quads.vert"
                fragmentShader: "quads.frag"
            }
        }
    }
}
