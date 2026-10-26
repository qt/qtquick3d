// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Each counting pass adds one to its own counter every time it executes.
// verifyPass, executing every frame after the others, shows green when the
// counters hold the values the test expects. Nesting orders the passes, but
// executing a nested pass does not execute the pass it is nested in.
// disabledPass has a group count of 0 until the test enables it.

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

            ComputePass {
                objectName: "onRequestPass"
                executionMode: ComputePass.OnRequest
                computeShader: "count_execution.comp"
                property ShaderStorageBuffer counters: counterBuffer
                property int slot: 0
                commands: [ Dispatch { } ]
            }

            ComputePass {
                objectName: "onRequestOuterPass"
                executionMode: ComputePass.OnRequest
                computeShader: "count_execution.comp"
                property ShaderStorageBuffer counters: counterBuffer
                property int slot: 1
                commands: [ Dispatch { } ]

                ComputePass {
                    objectName: "onRequestInnerPass"
                    executionMode: ComputePass.OnRequest
                    computeShader: "count_execution.comp"
                    property ShaderStorageBuffer counters: counterBuffer
                    property int slot: 2
                    commands: [ Dispatch { } ]
                }
            }

            ComputePass {
                id: disabledPass
                objectName: "disabledPass"
                executionMode: ComputePass.OnRequest
                computeShader: "count_execution.comp"
                property ShaderStorageBuffer counters: counterBuffer
                property int slot: 3
                property int groups: 0
                commands: [ Dispatch { groupCountX: disabledPass.groups } ]
            }
        }
    }
}
