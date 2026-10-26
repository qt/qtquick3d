// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// startPass sets the marker to 1, stepPass turns 1 into 2, and resetPass sets
// it back to 0. verifyPass shows green when it sees 2. All but startPass are
// in the PreColor stage, ordered by nesting and then declaration:
// stepPass, verifyPass, resetPass. Only when startPass executes before all of
// them, in the StartOfFrame stage, does stepPass find the 1 it needs.

import QtQuick
import QtQuick3D

Item {
    width: 400
    height: 400

    View3D {
        anchors.fill: parent

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "black"
            tonemapMode: SceneEnvironment.TonemapModeNone
            effects: [
                Effect {
                    property ShaderImage sourceImage: outputImage
                    passes: Pass {
                        shaders: Shader { stage: Shader.Fragment; shader: "displayimage.frag" }
                    }
                }
            ]
        }

        PerspectiveCamera {
            position: Qt.vector3d(0, 0, 300)
        }

        ShaderStorageBuffer {
            id: markerBuffer
            size: 16
        }

        ShaderImage {
            id: outputImage
            width: 400
            height: 400
            format: ShaderImage.RGBA8
        }

        ComputePass {
            computeShader: "verify_counts.comp"
            property ShaderStorageBuffer counters: markerBuffer
            property ShaderImage targetImage: outputImage
            property int expected0: 2
            property int expected1: 0
            property int expected2: 0
            property int expected3: 0
            commands: [
                Dispatch {
                    groupCountX: (outputImage.width + 7) / 8
                    groupCountY: (outputImage.height + 7) / 8
                }
            ]

            ComputePass {
                computeShader: "set_marker.comp"
                property ShaderStorageBuffer counters: markerBuffer
                property int requiredPrevious: 1
                property int value: 2
                commands: [ Dispatch { } ]
            }
        }

        ComputePass {
            executionStage: ComputePass.StartOfFrame
            computeShader: "set_marker.comp"
            property ShaderStorageBuffer counters: markerBuffer
            property int requiredPrevious: -1
            property int value: 1
            commands: [ Dispatch { } ]
        }

        ComputePass {
            computeShader: "set_marker.comp"
            property ShaderStorageBuffer counters: markerBuffer
            property int requiredPrevious: -1
            property int value: 0
            commands: [ Dispatch { } ]
        }
    }
}
