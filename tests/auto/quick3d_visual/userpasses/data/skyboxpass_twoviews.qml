// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// Two views, each drawing the sky with a SkyboxPass sub-pass. The left
// camera looks ahead, so the top of the view is sky; the right one looks
// straight down, so all of it is ground. Each view's sky has to be drawn
// with its own camera.

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 400
    height: 200

    component SkyView: View3D {
        property alias cameraRotation: camera.eulerRotation
        width: 200
        height: 200
        renderOverrides: View3D.DisableInternalPasses
        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.SkyBox
            lightProbe: Texture {
                textureData: ProceduralSkyTextureData {}
            }
        }

        PerspectiveCamera {
            id: camera
            position: Qt.vector3d(0, 0, 300)
        }

        RenderPassTexture {
            id: colorTex
            format: RenderPassTexture.RGBA8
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

    SkyView {
        x: 0
    }

    SkyView {
        x: 200
        cameraRotation: Qt.vector3d(-90, 0, 0)
    }
}
