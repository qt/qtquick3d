// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// ShaderStorageBuffer zeroInitialized and requestClear() test.
// Four buffers, one column each, green when the buffer holds the expected
// content and red otherwise:
//   1. untouchedBuf - never written, so zeroInitialized leaves it all zeros.
//   2. clearBuf     - written with 7 in the first frame, then requestClear().
//   3. clearValueBuf - written with 7 in the first frame, then requestClear(255),
//                     which makes every uint 0xffffffff. Its size of 14 bytes
//                     is rounded up to 16, so the last uint is only fully
//                     cleared when the rounded allocation is cleared as a whole.
//   4. resizedBuf   - written with 7 in the first frame, then shrunk from 256
//                     to 128 bytes. The size change allocates a new buffer,
//                     which zeroInitialized fills with zeros.
// The first frame shows red in columns 2-4. After it is shown, the write pass
// is switched off and the clears are requested, and the scene settles on four
// green columns.

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 400
    height: 400

    property bool cleared: false

    Connections {
        target: root.Window.window
        enabled: !root.cleared
        function onFrameSwapped() {
            root.cleared = true
            clearBuf.requestClear()
            clearValueBuf.requestClear(255)
            resizedBuf.size = 128
        }
    }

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
            id: untouchedBuf
            size: 16
        }

        ShaderStorageBuffer {
            id: clearBuf
            size: 16
        }

        ShaderStorageBuffer {
            id: clearValueBuf
            size: 14
        }

        ShaderStorageBuffer {
            id: resizedBuf
            size: 256
        }

        ShaderImage {
            id: outputImage
            width: 400
            height: 400
            format: ShaderImage.RGBA8
        }

        ComputePass {
            id: verifyPass
            computeShader: "storagebuffer_clear_verify.comp"
            property ShaderStorageBuffer untouchedBuffer: untouchedBuf
            property ShaderStorageBuffer clearBuffer: clearBuf
            property ShaderStorageBuffer clearValueBuffer: clearValueBuf
            property ShaderStorageBuffer resizedBuffer: resizedBuf
            property ShaderImage targetImage: outputImage
            commands: [
                Dispatch {
                    groupCountX: (outputImage.width + 7) / 8
                    groupCountY: (outputImage.height + 7) / 8
                    groupCountZ: 1
                }
            ]

            // Nested in the verify pass, so it runs first.
            ComputePass {
                id: writePass
                computeShader: "storagebuffer_clear_write.comp"
                property ShaderStorageBuffer clearBuffer: clearBuf
                property ShaderStorageBuffer clearValueBuffer: clearValueBuf
                property ShaderStorageBuffer resizedBuffer: resizedBuf
                commands: [
                    Dispatch {
                        groupCountX: root.cleared ? 0 : 1
                    }
                ]
            }
        }
    }
}
