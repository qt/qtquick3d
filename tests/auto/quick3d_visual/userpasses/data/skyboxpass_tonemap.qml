// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// SkyboxPass tonemapping test scene.
// The left view draws the sky with the built-in passes, the right one with
// a SkyboxPass sub-pass shown by a SimpleQuadRenderer. The sub-pass has to
// write the sky linear, as the SimpleQuadRenderer tonemaps what it shows,
// so both halves look the same.

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 400
    height: 200

    component SkyEnvironment: SceneEnvironment {
        backgroundMode: SceneEnvironment.SkyBox
        tonemapMode: SceneEnvironment.TonemapModeLinear
        lightProbe: Texture {
            textureData: ProceduralSkyTextureData {}
        }
    }

    View3D {
        x: 0
        width: 200
        height: 200
        environment: SkyEnvironment {}
        PerspectiveCamera {
            position: Qt.vector3d(0, 0, 300)
        }
    }

    View3D {
        x: 200
        width: 200
        height: 200
        renderOverrides: View3D.DisableInternalPasses
        environment: SkyEnvironment {}
        PerspectiveCamera {
            position: Qt.vector3d(0, 0, 300)
        }

        RenderPassTexture {
            id: colorTex
            format: RenderPassTexture.RGBA16F
        }

        RenderPass {
            id: mainPass
            clearColor: "black"
            commands: [
                ColorAttachment { target: colorTex },
                DepthStencilAttachment {},
                RenderablesFilter { renderableTypes: RenderablesFilter.None },
                SubRenderPass {
                    renderPass: RenderPass {
                        passMode: RenderPass.SkyboxPass
                    }
                }
            ]
        }

        SimpleQuadRenderer {
            texture: Texture {
                textureProvider: RenderOutputProvider {
                    textureSource: RenderOutputProvider.UserPassTexture
                    renderPass: mainPass
                    attachmentSelector: RenderOutputProvider.Attachment0
                }
            }
        }
    }
}
