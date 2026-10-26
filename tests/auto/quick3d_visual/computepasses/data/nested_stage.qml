// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// outerPass, in the StartOfFrame stage, copies counter 1 into counter 0.
// innerPass, nested in it and left in the default PreColor stage, adds one
// to counter 1. It executes in the StartOfFrame stage, before outerPass, so
// executing both in the same frame copies the new value.
// verifyPass shows green when the counters hold the values the test expects.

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
            id: counterBuffer
            size: 16
        }

        ShaderImage {
            id: outputImage
            width: 400
            height: 400
            format: ShaderImage.RGBA8
        }

        ComputePass {
            objectName: "verifyPass"
            computeShader: "verify_counts.comp"
            property ShaderStorageBuffer counters: counterBuffer
            property ShaderImage targetImage: outputImage
            property int expected0: 0
            property int expected1: 0
            property int expected2: 0
            property int expected3: 0
            // Changed by the test to render a frame without changing the others.
            property int tick: 0
            commands: [
                Dispatch {
                    groupCountX: (outputImage.width + 7) / 8
                    groupCountY: (outputImage.height + 7) / 8
                }
            ]
        }

        ComputePass {
            objectName: "outerPass"
            executionStage: ComputePass.StartOfFrame
            executionMode: ComputePass.OnRequest
            computeShader: "copy_count.comp"
            property ShaderStorageBuffer counters: counterBuffer
            property int source: 1
            property int target: 0
            commands: [ Dispatch { } ]

            ComputePass {
                objectName: "innerPass"
                executionMode: ComputePass.OnRequest
                computeShader: "count_execution.comp"
                property ShaderStorageBuffer counters: counterBuffer
                property int slot: 1
                commands: [ Dispatch { } ]
            }
        }
    }
}
