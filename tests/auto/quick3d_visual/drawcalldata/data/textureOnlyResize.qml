// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

import QtQuick
import QtQuick3D
import QtQuick3D.Helpers

Item {
    width: 640
    height: 480
    visible: true

    // The weighted blended order independent transparency composite and the
    // upscale of the screen space sky background only bind textures, and both
    // of those textures are recreated whenever the view is resized.
    View3D {
        anchors.fill: parent

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.SkyMaterial
            skyMaterial: ProceduralSkyMaterial {
                skyboxMode: SkyMaterial.ScreenSpaceHalf
            }
            oitMethod: SceneEnvironment.OITWeightedBlended
        }

        PerspectiveCamera {
            z: 300
        }

        DirectionalLight {
            eulerRotation.x: -45
        }

        Model {
            source: "#Cube"
            materials: PrincipledMaterial { baseColor: "white" }
        }

        Model {
            source: "#Sphere"
            x: 100
            materials: PrincipledMaterial {
                baseColor: "red"
                opacity: 0.5
                alphaMode: PrincipledMaterial.Blend
            }
        }
    }
}
