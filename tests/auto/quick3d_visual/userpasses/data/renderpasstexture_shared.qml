// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 400
    height: 200

    // Owned by the test and shared by both views, which render in the same window,
    // unless the test gives view B a texture of its own.
    required property RenderPassTexture externalTexture
    property RenderPassTexture textureB: externalTexture

    component PassView : View3D {
        property RenderPassTexture passTexture
        width: 200
        height: 200
        renderOverrides: View3D.DisableInternalPasses

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Color
            clearColor: "black"
        }

        PerspectiveCamera {
            objectName: "camera"
            position: Qt.vector3d(0, 0, 300)
        }

        RenderPass {
            id: texturePass
            materialMode: RenderPass.OriginalMaterial
            clearColor: "red"
            commands: [
                ColorAttachment { target: passTexture }
            ]
        }

        SimpleQuadRenderer {
            texture: Texture {
                textureProvider: RenderOutputProvider {
                    textureSource: RenderOutputProvider.UserPassTexture
                    renderPass: texturePass
                    attachmentSelector: RenderOutputProvider.Attachment0
                }
            }
        }
    }

    PassView {
        objectName: "viewA"
        x: 0
        passTexture: root.externalTexture
    }

    PassView {
        objectName: "viewB"
        x: 200
        passTexture: root.textureB
    }
}
