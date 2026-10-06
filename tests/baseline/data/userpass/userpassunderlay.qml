// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

// FRAGCOORD in direct rendering with a viewport offset in the window, while a
// user render pass is active.
//
// FRAGCOORD is relative to the View3D, so the main pass subtracts the view's
// window origin from gl_FragCoord. Offscreen passes, user passes included,
// render with an origin-zero viewport and must use a zero origin instead. Each
// view also has a user pass, so the origin has to be restored for the main
// pass after the user pass has been prepared.
//
// The material draws a checker of 20 px cells, with the first 10 px from the
// view's origin marked in blue. If the origin is wrong, the checker shifts and
// the blue bands disappear from the view edges.

import QtQuick
import QtQuick3D

Item {
    width: 800
    height: 480

    component FragCoordView: View3D {
        renderMode: View3D.Underlay
        environment: SceneEnvironment {
            clearColor: "black"
            backgroundMode: SceneEnvironment.Color
        }
        camera: OrthographicCamera {
            z: 100
        }

        Model {
            source: "#Rectangle"
            scale: Qt.vector3d(20, 20, 1)
            materials: CustomMaterial {
                shadingMode: CustomMaterial.Unshaded
                fragmentShader: "fcview.frag"
            }
        }

        RenderPassTexture {
            id: outputTexture
            format: RenderPassTexture.RGBA8
        }

        RenderPass {
            materialMode: RenderPass.OriginalMaterial
            clearColor: "blue"
            commands: [
                ColorAttachment {
                    target: outputTexture
                },
                DepthStencilAttachment {}
            ]
        }
    }

    FragCoordView {
        x: 30
        y: 20
        width: 340
        height: 340
    }

    FragCoordView {
        x: 410
        y: 50
        width: 340
        height: 300
    }
}
