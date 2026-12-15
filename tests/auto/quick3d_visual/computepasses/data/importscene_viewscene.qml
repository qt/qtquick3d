// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Passes in a scene that two View3Ds show. The passes are declared in
// viewA, and viewB imports viewA's scene. Each pass records the camera it
// executed with (viewA's is at x < 0, viewB's at x > 0) in marksBuffer, and
// the two quads in the scene show the records: the ComputePass's on the
// left, the RenderPass's on the right.

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 400
    height: 200

    property bool showA: true
    property bool consumerInB: false

    View3D {
        id: viewA
        x: 0
        width: 200
        height: 200
        visible: root.showA

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "gray"
            tonemapMode: SceneEnvironment.TonemapModeNone
        }

        PerspectiveCamera {
            position: Qt.vector3d(-1, 0, 300)
        }

        ShaderStorageBuffer {
            id: marksBuffer
            objectName: "marksBuffer"
            size: 8
        }

        ComputePass {
            computeShader: "importscene_mark.comp"
            property ShaderStorageBuffer marks: marksBuffer
            commands: [ Dispatch { } ]
        }

        RenderPassTexture {
            id: passTexture
            format: RenderPassTexture.RGBA8
        }

        RenderPass {
            id: renderPass
            materialMode: RenderPass.OverrideMaterial
            overrideMaterial: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                fragmentShader: "importscene_mark.frag"
                property ShaderStorageBuffer marks: marksBuffer
            }
            commands: [
                ColorAttachment { target: passTexture },
                DepthStencilAttachment { }
            ]
        }

        Model {
            source: "#Rectangle"
            x: -45
            scale: Qt.vector3d(0.7, 0.7, 1)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                fragmentShader: "importscene_display.frag"
                property ShaderStorageBuffer marks: marksBuffer
                property int slot: 0
            }
        }

        Model {
            source: "#Rectangle"
            x: 45
            scale: Qt.vector3d(0.7, 0.7, 1)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                fragmentShader: "importscene_display.frag"
                property ShaderStorageBuffer marks: marksBuffer
                property int slot: 1
            }
        }
    }

    View3D {
        x: 200
        width: 200
        height: 200
        importScene: viewA.scene

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "gray"
            tonemapMode: SceneEnvironment.TonemapModeNone
        }

        PerspectiveCamera {
            position: Qt.vector3d(1, 0, 300)
        }

        // Consumes the RenderPass's output in viewB, which makes the pass
        // execute in viewB too.
        Model {
            source: "#Cube"
            y: 70
            scale: Qt.vector3d(0.3, 0.3, 0.3)
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColorMap: Texture {
                    textureProvider: RenderOutputProvider {
                        textureSource: RenderOutputProvider.UserPassTexture
                        renderPass: root.consumerInB ? renderPass : null
                    }
                }
            }
        }
    }
}
