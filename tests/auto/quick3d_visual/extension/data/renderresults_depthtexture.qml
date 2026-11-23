// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import io.qt.tests.auto.Quick3DExtension

View3D {
    anchors.fill: parent

    extensions: [
        ResultProbe {
            renderPass: pass
        }
    ]

    PerspectiveCamera {
        z: 300
    }

    DirectionalLight {
    }

    RenderPassTexture {
        id: colorTexture
        format: RenderPassTexture.RGBA8
    }

    RenderPassTexture {
        id: depthTexture
        format: RenderPassTexture.Depth24Stencil8
    }

    RenderPass {
        id: pass
        commands: [
            ColorAttachment { target: colorTexture },
            DepthTextureAttachment { target: depthTexture }
        ]
    }

    Model {
        source: "#Cube"
        materials: PrincipledMaterial {
            baseColor: "red"
        }
    }

    // Shows the result of the render pass, which schedules it every frame.
    Model {
        source: "#Rectangle"
        x: 150
        materials: PrincipledMaterial {
            baseColorMap: Texture {
                textureProvider: RenderOutputProvider {
                    textureSource: RenderOutputProvider.UserPassTexture
                    renderPass: pass
                }
            }
        }
    }
}
