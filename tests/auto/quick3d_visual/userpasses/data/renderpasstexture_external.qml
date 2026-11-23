// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    id: root
    width: 200
    height: 200

    // Owned by the test, not by this scene; it outlives the View3D and the window.
    required property RenderPassTexture externalTexture

    View3D {
        objectName: "view"
        anchors.fill: parent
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
                ColorAttachment { target: root.externalTexture }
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
}
